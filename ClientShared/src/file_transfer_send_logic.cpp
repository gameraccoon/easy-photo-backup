// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/file_transfer_send_logic.h"

#include <fstream>

#include "common_shared/cryptography/noise/cipher_utils.h"
#include "common_shared/debug/assert.h"
#include "common_shared/network/protocol.h"
#include "common_shared/network/utils.h"
#include "common_shared/serialization/number_serialization.h"

namespace FileTransferSendLogic
{
	/// Files are sent in chunks of 1024 bytes + auth data,
	/// each message is encrypted separately,
	/// rekey is called after each message,
	/// no out-of-order messages allowed.
	/// If the file size does not align to 1024, the next file will be written right after
	/// in the same message if possible. All messages below 1024 bytes are padded with zeroes at the end.
	/// An answer is sent each 32 chunks, or at the end of the transmission.
	struct FileSendingState
	{
		constexpr static size_t ChunkSize = Protocol::FileExchange::ChunkSize;
		constexpr static size_t ChunksBetweenAnswers = Protocol::FileExchange::ChunksBetweenAnswers;
		constexpr static size_t AnswerChunkSize = Protocol::FileExchange::AnswerChunkSize;

		constexpr static uint32_t MbBetweenSavingState = 10;
		constexpr static uint32_t ChunksBetweenSavingState = (MbBetweenSavingState * 1024 * 1024) / ChunkSize;

#ifdef DEBUG_CHECKS
		constexpr static bool debugPrint = false;
#endif // DEBUG_CHECKS

		enum class DebugState
		{
			StartChunk,
			NewBatch,
			NewFile,
			FilesCount,
			FilePathSize,
			FilePath,
			FileSize,
			FileAlreadySentSize,
			FileContent,
			FileContentSkipped,
			EndFile,
			EndTransmission,
			EndChunk,
			Answer,
			AnswerExtraChunk,
		};

		void debugPrintState([[maybe_unused]] DebugState state)
		{
#ifdef DEBUG_CHECKS
			if constexpr (debugPrint)
			{
				switch (state)
				{
				case DebugState::StartChunk:
					Debug::Log::printDebug("Send:  /---------------\\\nSend: / #{:03}            \\", stats.chunksSent);
					break;
				case DebugState::NewBatch:
					Debug::Log::printDebug("Send: > ##  new batch ## <");
					break;
				case DebugState::NewFile:
					Debug::Log::printDebug("Send: > --- new file --- <");
					break;
				case DebugState::FilesCount:
					Debug::Log::printDebug("Send: |   files count    |");
					break;
				case DebugState::FilePathSize:
					Debug::Log::printDebug("Send: |  file path size  |");
					break;
				case DebugState::FilePath:
					Debug::Log::printDebug("Send: |    file path     |");
					break;
				case DebugState::FileSize:
					Debug::Log::printDebug("Send: |    file size     |");
					break;
				case DebugState::FileAlreadySentSize:
					Debug::Log::printDebug("Send: |  previous size   |");
					break;
				case DebugState::FileContent:
					Debug::Log::printDebug("Send: |   file content   |");
					break;
				case DebugState::FileContentSkipped:
					Debug::Log::printDebug("Send: |file content(skip)|");
					break;
				case DebugState::EndFile:
					Debug::Log::printDebug("Send: | --- end file --- |");
					break;
				case DebugState::EndTransmission:
					Debug::Log::printDebug("Send: | !! end stream !! |");
					break;
				case DebugState::EndChunk:
					Debug::Log::printDebug("Send: \\                 /\nSend:  \\---------------/");
					break;
				case DebugState::Answer:
					Debug::Log::printDebug("Send: [[   read answer  ]]");
					break;
				case DebugState::AnswerExtraChunk:
					Debug::Log::printDebug("Send: [[ read answer ++ ]]");
					break;
				default:
					break;
				}
			}
#endif // DEBUG_CHECKS
		}

		struct Stats
		{
			uint32_t filesSent = 0;
			uint32_t chunksSent = 0;

			std::chrono::system_clock::time_point lastStatsRecordingTime{};
			constexpr static std::chrono::system_clock::duration timeBetweenActivitySend = std::chrono::seconds(10);
		};

		struct TransferData
		{
			size_t currentFileIndex = 0;

			// we move out paths from here, but keep indices stable
			std::vector<std::filesystem::path> nativePaths;
			std::vector<size_t> filesAwaitingConfirmation;
			uint64_t firstAwaitingFileBytesConfirmed = 0;
			std::vector<std::filesystem::path> confirmedFilesCache;
			std::vector<size_t> skippedFutureFiles;
			std::vector<std::filesystem::path> rejectedPartialFiles;
			uint8_t recommendedNextBatchSize = 1;
		};

		struct BatchData
		{
			size_t firstFileIdx = 0;
			uint8_t batchSize = 1;

			uint64_t batchMetadataSizeBytes = 1;
			uint64_t batchMetadataWrittenBytes = 0;

			// cache so we don't need to recalculate it if split between chunks
			std::string currentFileNetworkPath;
			size_t metadataNextPathWritingOffset = 1;
			uint8_t metadataWrittenPaths = 0;
			bool isBatchMetadataProcessed = false;
		};

		struct CurrentFileData
		{
			uint64_t fileMetadataSizeBytes = 8;
			uint64_t fileMetadataWrittenBytes = 0;
			uint64_t fileSizeBytes = 0;
			uint64_t bytesReadFromFile = 0;
			bool isPartial = false;
		};

#ifdef WITH_TESTS
		Mocks mocks;
#endif
		Cryptography::ByteSequence<Cryptography::ByteSequenceTag::TempInternalBuffer, ChunkSize + Cryptography::CipherAuthDataSize> buffer;
		size_t bytesFilledInChunk = 0;

		CurrentFileData currentFileData;
		BatchData batchData;
		TransferData transferData;

		uint8_t serverIdx = 0;
		Stats stats;

		[[nodiscard]] bool isBufferEmpty() const noexcept
		{
			return bytesFilledInChunk == 0;
		}

		[[nodiscard]] bool isBufferFull() const noexcept
		{
			return bytesFilledInChunk == ChunkSize;
		}

		[[nodiscard]] bool hasBatchMetadataBeenFullyWritten() const noexcept
		{
			assertFatalRelease(batchData.batchMetadataWrittenBytes <= batchData.batchMetadataSizeBytes, "Logical error, we wrote more batch metadata than available. available: {}, written {}", batchData.batchMetadataSizeBytes, batchData.batchMetadataWrittenBytes);
			return batchData.batchMetadataWrittenBytes == batchData.batchMetadataSizeBytes;
		}

		[[nodiscard]] bool hasFileMetadataBeenFullyWritten() const noexcept
		{
			assertFatalRelease(currentFileData.fileMetadataWrittenBytes <= currentFileData.fileMetadataSizeBytes, "Logical error, we wrote more file metadata than available. available: {}, written {}", currentFileData.fileMetadataSizeBytes, currentFileData.fileMetadataWrittenBytes);
			return currentFileData.fileMetadataWrittenBytes == currentFileData.fileMetadataSizeBytes;
		}

		[[nodiscard]] bool isFileFullyWritten() const noexcept
		{
			return hasFileMetadataBeenFullyWritten() && currentFileData.bytesReadFromFile == currentFileData.fileSizeBytes;
		}

		[[nodiscard]] bool hasFileInProgress() const noexcept
		{
			return hasBatchMetadataBeenFullyWritten() && !isFileFullyWritten();
		}

		[[nodiscard]] bool haveUnconfirmedFiles() const noexcept
		{
			return !transferData.filesAwaitingConfirmation.empty();
		}

		[[nodiscard]] const std::filesystem::path& getFileNativeFilePath(size_t fileIndex) const noexcept
		{
			assertFatalRelease(fileIndex < transferData.nativePaths.size(), "Logical error: file index beyond files count");
			debugAssert(!transferData.nativePaths[fileIndex].empty(), "Logical error: trying to use path after moved?");
			return transferData.nativePaths[fileIndex];
		}

		[[nodiscard]] std::filesystem::path consumeFileNativeFilePath(size_t fileIndex) noexcept
		{
			assertFatalRelease(fileIndex < transferData.nativePaths.size(), "Logical error: file index beyond files count");
			debugAssert(!transferData.nativePaths[fileIndex].empty(), "Logical error: trying to move path twice?");
			return std::move(transferData.nativePaths[fileIndex]);
		}

		[[nodiscard]] bool consumeShouldFileBeSkipped(size_t fileIndex) noexcept
		{
			if (auto it = std::ranges::find(transferData.skippedFutureFiles, fileIndex); it != transferData.skippedFutureFiles.end())
			{
				debugAssert(it == transferData.skippedFutureFiles.begin(), "Logical error: Files were processed not in order or some index has not been removed");
				transferData.skippedFutureFiles.erase(it);
				return true;
			}

			return false;
		}

		void openFile(std::ifstream& stream, const std::filesystem::path& path)
		{
#ifdef WITH_TESTS
			if (mocks.openFile)
			{
				mocks.openFile(stream, path);
				return;
			}
#endif
			stream.open(path, std::ios::binary | std::ios::in);
		}

		uint64_t getFileLength(std::ifstream& file) const
		{
#ifdef WITH_TESTS
			if (mocks.getFileLength)
			{
				return mocks.getFileLength(file);
			}
#endif

			file.seekg(0, std::ios::end);
			const uint64_t size = static_cast<uint64_t>(file.tellg());
			file.seekg(0, std::ios::beg);
			return size;
		}

		bool isFileOpen(std::ifstream& stream) const
		{
#ifdef WITH_TESTS
			if (mocks.isFileOpen)
			{
				return mocks.isFileOpen(stream);
			}
#endif

			return stream.is_open();
		}

		void seek(std::ifstream& stream, size_t position) const
		{
#ifdef WITH_TESTS
			if (mocks.seek)
			{
				return mocks.seek(stream, position);
			}
#endif

			stream.seekg(position, std::ios::beg);
		}

		void readFileStreamIntoSpan(std::ifstream& stream, std::span<std::byte> bufferSpan)
		{
#ifdef WITH_TESTS
			if (mocks.readFileStreamIntoSpan)
			{
				mocks.readFileStreamIntoSpan(stream, bufferSpan);
				return;
			}
#endif

			stream.read(reinterpret_cast<char*>(bufferSpan.data()), bufferSpan.size());
		}

		[[nodiscard]] size_t partiallyWriteDataToChunk(std::span<const std::byte> data, size_t alreadyWrittenBytes) noexcept
		{
			assertFatalRelease(bytesFilledInChunk < ChunkSize && alreadyWrittenBytes < data.size(), "logical error, precondition failed, some of the sizes in partiallyWriteDataToChunk don't make sense");
			const size_t bytesToCopy = std::min(data.size() - alreadyWrittenBytes, ChunkSize - bytesFilledInChunk);
			std::copy(
				data.begin() + alreadyWrittenBytes,
				data.begin() + (alreadyWrittenBytes + bytesToCopy),
				buffer.raw.begin() + bytesFilledInChunk
			);
			bytesFilledInChunk += bytesToCopy;
			return bytesToCopy;
		}

		void setNextMetadataPathToSend(size_t fileIdx)
		{
			const std::filesystem::path& path = getFileNativeFilePath(fileIdx);
			auto utf8PathStr = path.u8string();
			batchData.currentFileNetworkPath = std::string(reinterpret_cast<const char*>(utf8PathStr.data()), utf8PathStr.size());
#ifdef WIN32
			std::replace(batchData.currentFileNetworkPath.begin(), batchData.currentFileNetworkPath.end(), '\\', '/');
#endif // WIN32

			batchData.batchMetadataSizeBytes += 2 + static_cast<uint64_t>(batchData.currentFileNetworkPath.size());
		}

		void newFile(size_t fileIdx, uint64_t size, uint64_t startBytePos) noexcept
		{
			transferData.currentFileIndex = fileIdx;

			if (transferData.currentFileIndex == 0 || transferData.currentFileIndex == batchData.firstFileIdx + batchData.batchSize)
			{
				batchData.firstFileIdx = fileIdx;
				batchData.batchSize = static_cast<uint8_t>(std::min(static_cast<size_t>(transferData.recommendedNextBatchSize), transferData.nativePaths.size() - fileIdx));
				batchData.batchMetadataSizeBytes = 1;
				batchData.batchMetadataWrittenBytes = 0;
				batchData.metadataWrittenPaths = 0;
				batchData.metadataNextPathWritingOffset = 1;
				batchData.isBatchMetadataProcessed = false;
				setNextMetadataPathToSend(fileIdx);

				debugPrintState(DebugState::NewBatch);
			}

			currentFileData.fileSizeBytes = size;
			currentFileData.bytesReadFromFile = startBytePos;
			currentFileData.isPartial = startBytePos > 0;
			currentFileData.fileMetadataSizeBytes = 8 + (currentFileData.isPartial ? sizeof(uint64_t) : 0);
			currentFileData.fileMetadataWrittenBytes = 0;

			debugPrintState(DebugState::NewFile);
		}

		bool writeMetadata(size_t offset, size_t size, uint64_t& metadataWritten, DebugState debugState, const auto& getData) noexcept
		{
			if (metadataWritten >= offset && metadataWritten < offset + size && !isBufferFull())
			{
				debugPrintState(debugState);
				metadataWritten += partiallyWriteDataToChunk(getData(), metadataWritten - offset);
			}

			return metadataWritten >= offset + size;
		}

		bool writeBatchMetadata(size_t offset, size_t size, DebugState debugState, const auto& getData) noexcept
		{
			return writeMetadata(offset, size, batchData.batchMetadataWrittenBytes, debugState, getData);
		}

		bool writeFileMetadata(size_t offset, size_t size, DebugState debugState, const auto& getData) noexcept
		{
			return writeMetadata(offset, size, currentFileData.fileMetadataWrittenBytes, debugState, getData);
		}

		void readFileIntoBuffer(std::ifstream& file) noexcept
		{
			if (!hasBatchMetadataBeenFullyWritten())
			{
				writeBatchMetadata(0, 1, DebugState::FilesCount, [this] {
					std::array<std::byte, 1> data;
					data[0] = static_cast<std::byte>(batchData.batchSize);
					return data;
				});

				for (uint8_t i = batchData.metadataWrittenPaths; i < batchData.batchSize; ++i)
				{
					if (!writeBatchMetadata(batchData.metadataNextPathWritingOffset, 2, DebugState::FilePathSize, [this] {
							std::array<std::byte, 2> data;
							Serialization::writeUint16(data[0], data[1], static_cast<uint16_t>(batchData.currentFileNetworkPath.size()));
							return data;
						}))
					{
						return;
					}

					if (!writeBatchMetadata(batchData.metadataNextPathWritingOffset + 2, batchData.currentFileNetworkPath.size(), DebugState::FilePath, [this] {
							return std::as_bytes(std::span(batchData.currentFileNetworkPath));
						}))
					{
						return;
					}

					batchData.metadataNextPathWritingOffset += 2 + batchData.currentFileNetworkPath.size();
					++batchData.metadataWrittenPaths;
					if (i + 1 < batchData.batchSize)
					{
						setNextMetadataPathToSend(batchData.firstFileIdx + i + 1);
					}

					// if we just finished writing batch metadata, continue to the block below before returning
					if (isBufferFull() && !hasBatchMetadataBeenFullyWritten())
					{
						return;
					}
				}
			}

			if (hasBatchMetadataBeenFullyWritten() && !batchData.isBatchMetadataProcessed)
			{
				for (uint8_t i = 0; i < batchData.batchSize; ++i)
				{
					transferData.filesAwaitingConfirmation.push_back(batchData.firstFileIdx + i);
				}
				batchData.isBatchMetadataProcessed = true;

				if (isBufferFull())
				{
					return;
				}
			}

			if (!hasFileMetadataBeenFullyWritten())
			{
				writeFileMetadata(0, 8, DebugState::FileSize, [this] {
					std::array<std::byte, 8> data;
					constexpr uint64_t partialBit = static_cast<uint64_t>(0b1) << (sizeof(uint64_t) * 8 - 1);
					Serialization::writeUint64(data, currentFileData.fileSizeBytes | (currentFileData.isPartial ? partialBit : 0));
					return data;
				});

				if (currentFileData.isPartial)
				{
					writeFileMetadata(8, 8, DebugState::FileAlreadySentSize, [this] {
						std::array<std::byte, 8> data;
						Serialization::writeUint64(data, currentFileData.bytesReadFromFile);
						return data;
					});
				}

				if (isBufferFull())
				{
					return;
				}
			}

			assertFatalRelease(hasBatchMetadataBeenFullyWritten() && hasFileMetadataBeenFullyWritten(), "Logical error, we should not get here before we finish writing metadata");
			debugPrintState(DebugState::FileContent);
			const size_t bytesToRead = std::min(currentFileData.fileSizeBytes - currentFileData.bytesReadFromFile, static_cast<uint64_t>(ChunkSize - bytesFilledInChunk));
			readFileStreamIntoSpan(file, std::span(buffer.raw.data() + bytesFilledInChunk, bytesToRead));
			currentFileData.bytesReadFromFile += bytesToRead;
			bytesFilledInChunk += bytesToRead;
			assertFatalRelease(currentFileData.bytesReadFromFile <= currentFileData.fileSizeBytes, "File read size bigger than file size, this should never happen");
		}

		[[nodiscard]] bool sendChunk(Network::RawSocket socket, Noise::CipherStateSending& sendingCipherstate) noexcept
		{
			if (bytesFilledInChunk != ChunkSize) [[unlikely]]
			{
				reportDebugError("We should never try to send partially filled chunks, should use fillRemainderWithZeroes");
				return false;
			}

			auto sendResult = Network::sendEncrypted(socket, buffer, bytesFilledInChunk, sendingCipherstate);
			if (sendResult.has_value()) [[unlikely]]
			{
				reportDebugError("Could not send file part: {}", *sendResult);
				return false;
			}

			if (Cryptography::EncryptResult result = Noise::Utils::rekey(sendingCipherstate); result != Cryptography::EncryptResult::Success)
			{
				reportDebugError("Could not call rekey function: {}", static_cast<int>(result));
				return false;
			}

			++stats.chunksSent;
			bytesFilledInChunk = 0;
			std::fill(buffer.raw.begin(), buffer.raw.end(), std::byte(0x00));

			return true;
		}

		[[nodiscard]] bool shouldReadAnswer() const noexcept
		{
			return stats.chunksSent != 0 && stats.chunksSent % ChunksBetweenAnswers == 0;
		}

		[[nodiscard]] bool shouldSaveState() const noexcept
		{
			return stats.chunksSent != 0 && stats.chunksSent % ChunksBetweenSavingState == 0;
		}

		void fillRemainderWithZeroes() noexcept
		{
			std::fill(buffer.raw.begin() + bytesFilledInChunk, buffer.raw.end(), std::byte(0x00));
			bytesFilledInChunk = ChunkSize;
		}

		void recordAndClearConfirmations(const std::vector<size_t>& errorIndices, const std::vector<size_t>& skipFileIndices) noexcept
		{
			const bool fileInProgress = hasFileInProgress();
			size_t errorIndexPos = 0;
			size_t skipFileIndexPos = 0;
			const size_t originalConfirmationSize = transferData.filesAwaitingConfirmation.size();
			const size_t errorIndicesSize = errorIndices.size();
			const size_t skipIndicesSize = skipFileIndices.size();
			const size_t currentFileIndex = transferData.currentFileIndex;
			bool isFileInProgressFailed = false;

			// record all files that were successfully received or skipped
			size_t writePos = 0;
			for (size_t readPos = 0; readPos < originalConfirmationSize; ++readPos)
			{
				const size_t fileIndex = transferData.filesAwaitingConfirmation[readPos];
				const bool isFileFullySent = fileIndex < currentFileIndex || (fileIndex == currentFileIndex && !fileInProgress);
				bool isFileSkipped = false;
				bool fileHasErrors = false;

				if (errorIndexPos < errorIndicesSize && errorIndices[errorIndexPos] == readPos)
				{
					++errorIndexPos;
					fileHasErrors = true;
				}

				if (skipFileIndexPos < skipIndicesSize && skipFileIndices[skipFileIndexPos] == readPos)
				{
					++skipFileIndexPos;
					isFileSkipped = true;
				}

				if (fileIndex == currentFileIndex && fileInProgress && fileHasErrors)
				{
					isFileInProgressFailed = true;
				}

				debugAssert(fileHasErrors || !isFileSkipped, "Can't have skipped file indices that are not in error indices");

				// files can be skipped before they are fully sent
				if ((!fileHasErrors && isFileFullySent) || isFileSkipped)
				{
					transferData.confirmedFilesCache.push_back(consumeFileNativeFilePath(fileIndex));
					++stats.filesSent;
				}
				if (!isFileFullySent && !fileHasErrors)
				{
					transferData.filesAwaitingConfirmation[writePos] = fileIndex;
					++writePos;
				}
				if (fileHasErrors && fileIndex > currentFileIndex)
				{
					transferData.skippedFutureFiles.push_back(fileIndex);
				}
			}

			// erase removed records
			transferData.filesAwaitingConfirmation.resize(writePos);

			if (errorIndices.size() > 0)
			{
				transferData.recommendedNextBatchSize = static_cast<uint8_t>(std::min(transferData.recommendedNextBatchSize * 10, 127));
			}
			else
			{
				transferData.recommendedNextBatchSize = static_cast<uint8_t>(std::max(transferData.recommendedNextBatchSize / 10, 1));
			}

			if (isFileInProgressFailed)
			{
				// current file was rejected, stop reading it
				currentFileData.bytesReadFromFile = currentFileData.fileSizeBytes;
				currentFileData.fileMetadataWrittenBytes = currentFileData.fileMetadataSizeBytes;
			}

			if (!fileInProgress || isFileInProgressFailed)
			{
				transferData.firstAwaitingFileBytesConfirmed = 0;
			}
			else
			{
				transferData.firstAwaitingFileBytesConfirmed = currentFileData.bytesReadFromFile;
			}
		}

		[[nodiscard]] bool readAnswer(Network::RawSocket socket, Noise::CipherStateReceiving& receivingCipherstate) noexcept
		{
			// read the big comment in Protocol::FileExchange for the explanation

			constexpr size_t BitsetOffset = 2;

			debugPrintState(DebugState::Answer);

			if (transferData.filesAwaitingConfirmation.empty()) [[unlikely]]
			{
				reportDebugError("Reading confirmation when have no files needing to confirm");
				return false;
			}

			Cryptography::ByteSequence<Cryptography::ByteSequenceTag::TempInternalBuffer, AnswerChunkSize + Cryptography::CipherAuthDataSize> receivingBuffer;

			size_t posInChunk = 0;
			auto readChunk = [socket, &receivingBuffer, &receivingCipherstate, &posInChunk] {
				size_t bytesReceived = 0;
				if (auto result = Network::recvEncrypted(socket, receivingBuffer, bytesReceived, receivingCipherstate); result.has_value()) [[unlikely]]
				{
					reportDebugError("Could not recv answer chunk: {}", *result);
					return false;
				}

				if (bytesReceived != AnswerChunkSize) [[unlikely]]
				{
					reportDebugError("Unexpected answer chunk size {}", bytesReceived);
					return false;
				}

				if (Cryptography::EncryptResult result = Noise::Utils::rekey(receivingCipherstate); result != Cryptography::EncryptResult::Success)
				{
					reportDebugError("Could not call rekey function: {}", static_cast<int>(result));
					return false;
				}
				posInChunk = 0;

				return true;
			};

			if (!readChunk())
			{
				return false;
			}

			const uint16_t statusesToRead = Serialization::readUint16(receivingBuffer.raw[0], receivingBuffer.raw[1]);
			posInChunk += 2;

			// make sure it won't compile if we configure the file transfer logic in a way that is not supported
			static_assert(AnswerChunkSize >= 3, "This code doesn't expect answer chunk size less than 3 bytes");
			static_assert(ChunksBetweenAnswers * ChunkSize > 2 + 8, "We can't have less data sent between answers than the size of the static metadata + 1");

			if (statusesToRead != transferData.filesAwaitingConfirmation.size())
			{
				reportDebugError("Received unexpected number of file statuses expected {} got {}", transferData.filesAwaitingConfirmation.size(), statusesToRead);
				return false;
			}

			const size_t bytesInBitset = (statusesToRead + 7) / 8;

			const size_t bitsetChunks = (BitsetOffset + bytesInBitset + AnswerChunkSize - 1) / AnswerChunkSize;

			if (bitsetChunks == 1) [[likely]]
			{
				size_t popcount = 0;
				for (size_t i = 0; i < bytesInBitset; ++i)
				{
					popcount += std::popcount(static_cast<uint8_t>(receivingBuffer.raw[BitsetOffset + i]));
				}

				// this is the most likely situation, that we have only a few files that got confirmed
				if (popcount == 0) [[likely]]
				{
					recordAndClearConfirmations({}, {});
					return true;
				}
			}

			// process error cases, or multi-block bistet
			size_t errorStartIndex = 0;
			size_t bytePosInBitset = 0;
			std::vector<size_t> errorFileIndices;
			errorFileIndices.reserve(statusesToRead);
			for (size_t chunkIdx = 0; chunkIdx < bitsetChunks; ++chunkIdx)
			{
				if (posInChunk == AnswerChunkSize)
				{
					debugPrintState(DebugState::AnswerExtraChunk);
					if (!readChunk())
					{
						return false;
					}
				}

				for (; bytePosInBitset < bytesInBitset && posInChunk < AnswerChunkSize; ++bytePosInBitset, ++posInChunk)
				{
					const uint8_t byte = static_cast<uint8_t>(receivingBuffer.raw[posInChunk]);

					for (size_t j = 0; j < 8; ++j)
					{
						if ((byte & (static_cast<uint8_t>(1) << (7 - j))) != 0)
						{
							errorFileIndices.push_back(errorStartIndex + j);
						}
					}
					errorStartIndex += 8;
				}

				for (size_t i : errorFileIndices)
				{
					if (i >= transferData.filesAwaitingConfirmation.size())
					{
						reportDebugError("We got out of bounds error file index, this means client and server did not agree on the file transfer state. got {}, max {}", i, transferData.filesAwaitingConfirmation.size());
						return false;
					}
				}
			}

			assertFatalRelease(posInChunk == (BitsetOffset + bytesInBitset) % AnswerChunkSize || posInChunk == AnswerChunkSize, "Unexpected chunk pos {} == {}", posInChunk, (BitsetOffset + bytesInBitset) % AnswerChunkSize);

			const size_t errorsArraySize = errorFileIndices.size();
			const size_t chunksToReceive = (posInChunk + errorsArraySize + AnswerChunkSize - 1) / AnswerChunkSize;
			assertFatalRelease(chunksToReceive != 0, "Can't have zero chunks to send as an answer");

			errorStartIndex = 0;
			std::vector<size_t> skipFileIndices;
			for (size_t chunkIdx = 0; chunkIdx < chunksToReceive; ++chunkIdx)
			{
				for (; errorStartIndex < errorFileIndices.size() && posInChunk < AnswerChunkSize; ++errorStartIndex, ++posInChunk)
				{
					const size_t fileIdx = errorFileIndices[errorStartIndex];
					switch (static_cast<uint8_t>(receivingBuffer.raw[posInChunk]))
					{
					case static_cast<uint8_t>(Protocol::FileExchange::FileReceiveStatus::BadFilePath):
					case static_cast<uint8_t>(Protocol::FileExchange::FileReceiveStatus::CorruptedFile):
					case static_cast<uint8_t>(Protocol::FileExchange::FileReceiveStatus::CouldNotCreate):
					case static_cast<uint8_t>(Protocol::FileExchange::FileReceiveStatus::CouldNotWriteToFile):
					case static_cast<uint8_t>(Protocol::FileExchange::FileReceiveStatus::CouldNotRead):
						// ToDo: log an error
						break;
					case static_cast<uint8_t>(Protocol::FileExchange::FileReceiveStatus::PartMissing):
						transferData.rejectedPartialFiles.push_back(getFileNativeFilePath(transferData.filesAwaitingConfirmation[fileIdx]));
						break;
					case static_cast<uint8_t>(Protocol::FileExchange::FileReceiveStatus::AlreadyExists):
						skipFileIndices.push_back(fileIdx);
						break;
					default:
						reportDebugError("Unknown file error status {}", static_cast<uint8_t>(receivingBuffer.raw[posInChunk]));
						return false;
					}

					if (fileIdx >= transferData.filesAwaitingConfirmation.size()) [[unlikely]]
					{
						reportDebugError("File confirmation index out of bounds {} of {}", fileIdx, transferData.filesAwaitingConfirmation.size());
						return false;
					}
				}

				if (chunkIdx + 1 < chunksToReceive)
				{
					debugPrintState(DebugState::AnswerExtraChunk);
					debugAssert(posInChunk == AnswerChunkSize, "We finished reading not last chunk too early: {}", posInChunk);

					if (!readChunk())
					{
						return false;
					}
				}
			}

			recordAndClearConfirmations(errorFileIndices, skipFileIndices);
			return true;
		}
	};

	enum class ActivityType
	{
		Continue,
		EndError,
		EndSuccess,
	};

	static void recordActivity(FileSendingState& sendingState, ClientSentFilesStorage& storage, ActivityType type, std::string&& additionalInfo)
	{
		const auto now = std::chrono::system_clock::now();

		if (type == ActivityType::Continue && now < sendingState.stats.lastStatsRecordingTime + FileTransferSendLogic::FileSendingState::Stats::timeBetweenActivitySend)
		{
			return;
		}

		ClientSentFilesStorage::ActivityJournalRecord::Type recordType = ClientSentFilesStorage::ActivityJournalRecord::Type::Unknown;
		switch (type)
		{
		case ActivityType::Continue:
			recordType = ClientSentFilesStorage::ActivityJournalRecord::Type::Continuation;
			break;
		case ActivityType::EndError:
			recordType = ClientSentFilesStorage::ActivityJournalRecord::Type::EndError;
			break;
		case ActivityType::EndSuccess:
			recordType = ClientSentFilesStorage::ActivityJournalRecord::Type::EndSuccessfully;
			break;
		}

		storage.addActivityJournalRecord(ClientSentFilesStorage::ActivityJournalRecord{
			.timestampMs = ClientSentFilesStorage::ActivityJournalRecord::convertTimeToMs(now),
			.bytesTransferred = static_cast<uint64_t>(sendingState.stats.chunksSent * FileSendingState::ChunkSize),
			.filesCount = sendingState.stats.filesSent,
			.type = recordType,
			.additionalInfo = std::move(additionalInfo),
		});

		sendingState.stats.lastStatsRecordingTime = now;
	}

	static void recordSentFiles(FileSendingState& sendingState, ClientSentFilesStorage& storage, ActivityType activityType, std::string&& error) noexcept
	{
		if (activityType != ActivityType::Continue || sendingState.shouldSaveState())
		{
			std::filesystem::path partiallySentFile;
			const size_t partiallySentFileSentBytes = sendingState.transferData.firstAwaitingFileBytesConfirmed;
			if (partiallySentFileSentBytes > 0)
			{
				partiallySentFile = sendingState.getFileNativeFilePath(sendingState.transferData.currentFileIndex);
			}
			const bool isSuccess = storage.addSentFiles(sendingState.serverIdx, sendingState.transferData.confirmedFilesCache, partiallySentFile, partiallySentFileSentBytes, sendingState.transferData.rejectedPartialFiles);
			if (isSuccess)
			{
				sendingState.transferData.confirmedFilesCache.clear();
				sendingState.transferData.rejectedPartialFiles.clear();
			}
		}

		if (!error.empty())
		{
			reportDebugError("{}", error);
		}

		recordActivity(sendingState, storage, activityType, std::move(error));
	}

	void sendFiles(std::vector<std::filesystem::path>&& files, const std::vector<uint64_t>& previouslySentBytes, const std::filesystem::path& commonRoot, Network::RawSocket socket, ClientSentFilesStorage& storage, uint8_t serverIdx, Noise::CipherStateSending& sendingCipherstate, Noise::CipherStateReceiving& receivingCipherState, [[maybe_unused]] Mocks mocks) noexcept
	{
		FileSendingState sendingState;
		sendingState.serverIdx = serverIdx;
		sendingState.transferData.nativePaths = std::move(files);

		{
			const auto now = std::chrono::system_clock::now();
			storage.addActivityJournalRecord(ClientSentFilesStorage::ActivityJournalRecord{
				.timestampMs = ClientSentFilesStorage::ActivityJournalRecord::convertTimeToMs(now),
				.filesCount = static_cast<uint32_t>(sendingState.transferData.nativePaths.size()),
				.type = ClientSentFilesStorage::ActivityJournalRecord::Type::Start,
			});
			sendingState.stats.lastStatsRecordingTime = now;
		}

#ifdef WITH_TESTS
		sendingState.mocks = std::move(mocks);
#endif

		sendingState.debugPrintState(FileSendingState::DebugState::StartChunk);

		try
		{
			for (size_t fileIdx = 0; fileIdx < sendingState.transferData.nativePaths.size(); ++fileIdx)
			{
				const bool shouldFileBeSkipped = sendingState.consumeShouldFileBeSkipped(fileIdx);
				if (shouldFileBeSkipped)
				{
					continue;
				}

				const std::filesystem::path& relativePath = sendingState.transferData.nativePaths[fileIdx];
				uint64_t partialSendStartByte = fileIdx < previouslySentBytes.size() ? previouslySentBytes[fileIdx] : 0;

				std::ifstream file;
				std::filesystem::path absoluteFilePath = commonRoot / relativePath;
				sendingState.openFile(file, absoluteFilePath);

				if (!sendingState.isFileOpen(file)) [[unlikely]]
				{
					return recordSentFiles(sendingState, storage, ActivityType::EndError, std::format("Could not open file for reading: {}", relativePath.string()));
				}
				const uint64_t fileLength = sendingState.getFileLength(file);
				// ToDo: should also save and check hash here, since the file may have changed since we started sending it
				if (fileLength <= partialSendStartByte)
				{
					partialSendStartByte = 0;
				}

				sendingState.newFile(fileIdx, fileLength, partialSendStartByte);

				if (sendingState.currentFileData.isPartial)
				{
					sendingState.seek(file, partialSendStartByte);
				}

				while (true)
				{
					sendingState.readFileIntoBuffer(file);

					if (sendingState.isBufferFull())
					{
						sendingState.debugPrintState(FileSendingState::DebugState::EndChunk);

						if (!sendingState.sendChunk(socket, sendingCipherstate))
						{
							return recordSentFiles(sendingState, storage, ActivityType::EndError, "Could not send chunk");
						}

						if (sendingState.shouldReadAnswer())
						{
							if (!sendingState.readAnswer(socket, receivingCipherState))
							{
								return recordSentFiles(sendingState, storage, ActivityType::EndError, "Could not read answer");
							}
						}

						recordSentFiles(sendingState, storage, ActivityType::Continue, std::string{});

						sendingState.debugPrintState(FileSendingState::DebugState::StartChunk);
					}

					if (sendingState.isFileFullyWritten())
					{
						sendingState.debugPrintState(FileSendingState::DebugState::EndFile);
						break;
					}
				}
			}

			// append a zero byte to signify the end of the transmission
			{
				sendingState.debugPrintState(FileSendingState::DebugState::FilesCount);
				size_t endingBytesWritten = 0;
				std::array<std::byte, 1> endingBytes = {};
				while (endingBytesWritten < endingBytes.size())
				{
					endingBytesWritten += sendingState.partiallyWriteDataToChunk(endingBytes, endingBytesWritten);
					if (sendingState.isBufferFull())
					{
						if (!sendingState.sendChunk(socket, sendingCipherstate))
						{
							return recordSentFiles(sendingState, storage, ActivityType::EndError, "Could not send chunk");
						}

						if (sendingState.shouldReadAnswer())
						{
							if (!sendingState.readAnswer(socket, receivingCipherState))
							{
								return recordSentFiles(sendingState, storage, ActivityType::EndError, "Could not read answer");
							}
						}
					}
				}
			}

			// send the remainder of the buffer padded with zeroes
			if (!sendingState.isBufferEmpty())
			{
				if (!sendingState.isBufferFull())
				{
					sendingState.fillRemainderWithZeroes();
				}

				if (!sendingState.sendChunk(socket, sendingCipherstate))
				{
					return recordSentFiles(sendingState, storage, ActivityType::EndError, "Could not send chunk");
				}

				sendingState.debugPrintState(FileSendingState::DebugState::EndChunk);
			}

			if (sendingState.haveUnconfirmedFiles())
			{
				if (!sendingState.readAnswer(socket, receivingCipherState))
				{
					return recordSentFiles(sendingState, storage, ActivityType::EndError, "Could not read answer");
				}
			}

			assertRelease(sendingState.transferData.filesAwaitingConfirmation.empty(), "Did not expect to have non-empty array of files awaiting confirmation at the end of successful transmission {}", sendingState.transferData.filesAwaitingConfirmation.size());
		}
		catch (std::exception& e)
		{
			return recordSentFiles(sendingState, storage, ActivityType::EndError, std::format("An exception caught when sending files: {}", e.what()));
		}
		catch (...)
		{
			return recordSentFiles(sendingState, storage, ActivityType::EndError, "An exception caught when sending files");
		}

		return recordSentFiles(sendingState, storage, ActivityType::EndSuccess, std::string{});
	}
} // namespace FileTransferSendLogic
