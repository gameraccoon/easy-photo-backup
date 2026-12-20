// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/file_send_helpers.h"

#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/debug/assert.h"
#include "common_shared/template_utils.h"

#include "client_shared/requests.h"
#include "client_shared/send_files_interactive_request.h"

namespace FileSendHelpers
{
	void collectFilesFromDirectory(
		const std::filesystem::path& folderPath,
		const std::filesystem::path& commonRoot,
		std::vector<std::filesystem::path>& inOutFiles
	) noexcept
	{
		try
		{
			if (!std::filesystem::exists(folderPath))
			{
				reportDebugError("Path {} does not exist", folderPath.string());
				return;
			}

			for (const std::filesystem::directory_entry& dirEntry : std::filesystem::recursive_directory_iterator(folderPath))
			{
				if (!std::filesystem::is_directory(dirEntry))
				{
					inOutFiles.push_back(dirEntry.path().lexically_relative(commonRoot));
				}
			}
		}
		catch (std::exception& e)
		{
			reportDebugError("An exception caught when reading files: {}", e.what());
		}
		catch (...)
		{
			reportDebugError("An exception caught when reading files");
		}

		return;
	}

	void addJournalRecordCheckForNewFiles(ClientSentFilesStorage& clientSentFilesStorage) noexcept
	{
		const std::chrono::duration activityJournalRecordRetainingTime = std::chrono::days(7);
		const std::chrono::system_clock::time_point timeNow = std::chrono::system_clock::now();
		clientSentFilesStorage.truncateLastActivityJournalRecords(
			static_cast<uint64_t>(
				std::chrono::duration_cast<std::chrono::milliseconds>(
					(timeNow - activityJournalRecordRetainingTime).time_since_epoch()
				)
					.count()
			)
		);

		clientSentFilesStorage.addActivityJournalRecord(ClientSentFilesStorage::ActivityJournalRecord{
			.timestampMs = ClientSentFilesStorage::ActivityJournalRecord::convertTimeToMs(timeNow),
			.bytesTransferred = 0,
			.filesCount = 0,
			.type = ClientSentFilesStorage::ActivityJournalRecord::Type::CheckForNewFiles,
		});
	}

	std::optional<std::string> sendFiles(
		const ClientConfigStorage::ServerBinding& serverBinding,
		ClientSentFilesStorage& clientSentFilesStorage,
		const ServerConnectionInfo& serverInfo,
		std::vector<std::filesystem::path>&& filePaths,
		const std::filesystem::path& commonRoot
	) noexcept
	{
		if (filePaths.empty())
		{
			return std::nullopt;
		}

		std::vector<uint64_t> previouslySentBytes;
		clientSentFilesStorage.sortForwardPartiallySentFiles(serverBinding.serverIdx, filePaths, previouslySentBytes);

		std::optional<uint32_t> identificationTagIndexResult = clientSentFilesStorage.consumeNextIdentificationKeyIndicesInPeriod(serverBinding.serverIdx, ClientConfigStorage::IdentificationTagType::EncryptedRequest, Cryptography::IdentificationTagsUtils::getCurrentDayIndex(), 1);
		if (!identificationTagIndexResult.has_value())
		{
			reportDebugError("Logical error: could not generate new identification tag index");
			return "Could not generate new identification tag index in the period";
		}

		const uint64_t identificationTag = Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(serverBinding.encryptedRequestIdentificationHash, Cryptography::IdentificationTagsUtils::getCurrentDayIndex(), *identificationTagIndexResult);

		RequestAnswers::RequestAnswer SendFilesAnswer = Requests::prepareConnectionAndProcess(
			serverInfo.address.ip.data(),
			serverInfo.address.addressType,
			serverInfo.address.port,
			[identificationTag, &storageSentFiles = clientSentFilesStorage, &serverBinding, files = std::move(filePaths), &previouslySentBytes, &commonRoot](Network::RawSocket socket) mutable -> RequestAnswers::RequestAnswer {
				return Requests::sendAndProcessSendFilesInteractiveRequest(socket, identificationTag, storageSentFiles, serverBinding, std::move(files), previouslySentBytes, std::filesystem::path(commonRoot));
			}
		);

		return std::visit(
			VisitLambda{
				[](RequestAnswers::SendFiles&&) -> std::optional<std::string> {
					return std::nullopt;
				},
				[](RequestAnswers::UnsupportedProtocolVersion&& unsupportedProtocolVersion) -> std::optional<std::string> {
					return std::format("The server rejected our protocol version, expected version {}", unsupportedProtocolVersion.firstSupportedProtocolVersion);
				},
				[](RequestAnswers::Error&& answerReadError) -> std::optional<std::string> {
					return answerReadError.errorMessage;
				},
				[](RequestAnswers::LogicalError&& answerReadError) -> std::optional<std::string> {
					return answerReadError.errorMessage;
				},
				[](auto&&) -> std::optional<std::string> {
					return "logical error, unexpected answer";
				},
			},
			std::move(SendFilesAnswer)
		);
	}

	[[nodiscard]] std::pair<size_t, size_t> countUnsentFiles(
		ClientConfigStorage& clientConfigStorage,
		ClientSentFilesStorage& clientSentFilesStorage,
		const std::vector<std::filesystem::path>& relativeFilePaths
	) noexcept
	{
		const uint64_t serverBitmask = clientConfigStorage.getConfirmedServersAsBitmask();
		return clientSentFilesStorage.countUnsentFiles(serverBitmask, relativeFilePaths);
	}
} // namespace FileSendHelpers
