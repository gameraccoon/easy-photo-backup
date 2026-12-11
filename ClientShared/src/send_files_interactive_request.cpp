// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/send_files_interactive_request.h"

#include <algorithm>

#include "common_shared/cryptography/noise/cipher_utils.h"
#include "common_shared/cryptography/noise/noise_kk_handshake.h"
#include "common_shared/debug/assert.h"
#include "common_shared/network/protocol.h"
#include "common_shared/network/utils.h"
#include "common_shared/serialization/number_serialization.h"

#include "client_shared/file_transfer_send_logic.h"

namespace Requests
{
	bool processKkHandshake(Network::RawSocket socket, const uint64_t identificationTag, const ClientConfigStorage::ServerBinding& serverBinding, Noise::CipherStateSending& outSendingCipherState, Noise::CipherStateReceiving& outReceivingCipherState) noexcept
	{
		using namespace Noise;

		constexpr size_t FirstMessagePreludeSize = sizeof(uint64_t);
		constexpr size_t SecondMessagePreludeSize = sizeof(Protocol::RequestAnswerId);

		InitiatorHandshakeState handshakeState = NoiseKK::initializeInitiator(serverBinding.staticKeys, serverBinding.remoteStaticKey);

		constexpr size_t BufferSize = std::max(FirstMessagePreludeSize + NoiseKK::Message1ExpectedSize, SecondMessagePreludeSize + NoiseKK::Message2ExpectedSize);
		Cryptography::ByteSequence<Cryptography::ByteSequenceTag::TempInternalBuffer, BufferSize> buffer;

		{
			static_assert(buffer.size() >= NoiseKK::Message1ExpectedSize + FirstMessagePreludeSize, "Buffer size is too small to fit the first KK message");

			size_t cursor = 0;
			static_assert(buffer.raw.size() >= sizeof(uint64_t));
			Serialization::writeUint64(std::span<std::byte>(buffer).subspan(0, sizeof(uint64_t)), identificationTag);
			cursor += FirstMessagePreludeSize;

			NoiseKK::AppendHandshakeMessage1Result result = NoiseKK::appendHandshakeMessage1(
				handshakeState,
				buffer,
				cursor
			);

			if (result.has_value())
			{
				reportDebugError("First KK message was not created correctly {}", static_cast<int>(*result));
				return false;
			}

			if (cursor != NoiseKK::Message1ExpectedSize + FirstMessagePreludeSize)
			{
				reportDebugError("First KK message had unexpected size {}", cursor);
				return false;
			}

			const auto sendResult = Network::send(socket, std::span<std::byte>(buffer.raw.data(), cursor));
			if (sendResult.has_value())
			{
				reportDebugError("Could not send the first KK message: {}", *sendResult);
				return false;
			}
		}

		{
			static_assert(buffer.size() >= NoiseKK::Message2ExpectedSize + SecondMessagePreludeSize, "Buffer size is too small to fit the second KK message");

			size_t readBytes = 0;
			if (auto result = Network::recv(socket, buffer, SecondMessagePreludeSize, readBytes); result.has_value())
			{
				reportDebugError("Could not recv the prelude of the second KK message: {}", *result);
				return false;
			}

			if (buffer.raw[0] != static_cast<std::byte>(Protocol::RequestAnswerId::SendFiles))
			{
				reportDebugError("Unexpected second KK message prelude {}", static_cast<uint8_t>(buffer.raw[0]));
				return false;
			}
		}
		{
			size_t readBytes = 0;
			if (auto result = Network::recv(socket, buffer, NoiseKK::Message2ExpectedSize, readBytes); result.has_value())
			{
				reportDebugError("Could not recv the second KK message: {}", *result);
				return false;
			}

			size_t cursor = 0;
			NoiseKK::ProcessHandshakeMessage2Result result = NoiseKK::processHandshakeMessage2(
				std::move(handshakeState),
				buffer,
				cursor
			);

			if (cursor != readBytes)
			{
				reportDebugError("We read unexpected number of bytes for the second KK handshake message {} {}", readBytes, cursor);
				return false;
			}

			if (std::holds_alternative<NoiseKK::HandshakeResult>(result))
			{
				if (std::holds_alternative<NoiseKK::HandshakeResult>(result))
				{
					outSendingCipherState = std::move(std::get<NoiseKK::HandshakeResult>(result).sendingCipherState);
					outReceivingCipherState = std::move(std::get<NoiseKK::HandshakeResult>(result).receivingCipherState);
					return true;
				}
			}
		}
		return false;
	}

	RequestAnswers::RequestAnswer sendAndProcessSendFilesInteractiveRequest(
		Network::RawSocket socket,
		uint64_t identificationTag,
		ClientSentFilesStorage& storageSentFiles,
		const ClientConfigStorage::ServerBinding& serverBinding,
		std::vector<std::filesystem::path>&& files,
		const std::vector<uint64_t>& previouslySentBytes,
		const std::filesystem::path& commonRoot
	) noexcept
	{
		constexpr const int FileTransferMessagesTimeoutSeconds = 20;
		constexpr const int FileTransferMessagesTimeoutMicroseconds = 0;

		Noise::CipherStateSending sendingCipherState;
		Noise::CipherStateReceiving receivingCipherState;
		if (!processKkHandshake(socket, identificationTag, serverBinding, sendingCipherState, receivingCipherState))
		{
			reportDebugError("Failed to process KK handshake");
			return RequestAnswers::ErrorNoHandling{};
		}

		// increase the timeouts for the rest of the handshake
		if (const auto result = Network::setSocketTimeout(socket, Network::SOCKET_OPTION_RCVTIMEO, FileTransferMessagesTimeoutSeconds, FileTransferMessagesTimeoutMicroseconds); result.has_value())
		{
			reportDebugError("Could not set SO_RCVTIMEO to a connection socket: {}", *result);
			return RequestAnswers::ErrorNoHandling{};
		}

		if (const auto result = Network::setSocketTimeout(socket, Network::SOCKET_OPTION_SNDTIMEO, FileTransferMessagesTimeoutSeconds, FileTransferMessagesTimeoutMicroseconds); result.has_value())
		{
			reportDebugError("Could not set SO_SNDTIMEO to a connection socket: {}", *result);
			return RequestAnswers::ErrorNoHandling{};
		}

		std::array<std::byte, 3 + Cryptography::CipherAuthDataSize> buffer;
		Serialization::writeUint16(buffer[0], buffer[1], Protocol::NetworkProtocolVersion);
		buffer[2] = static_cast<std::byte>(Protocol::RequestId::SendFiles);
		auto sendResult = Network::sendEncrypted(socket, buffer, 3, sendingCipherState);
		if (sendResult.has_value()) [[unlikely]]
		{
			reportDebugError("Could not send send file request prelude: {}", *sendResult);
			return RequestAnswers::ErrorNoHandling{};
		}

		if (Cryptography::EncryptResult result = Noise::Utils::rekey(sendingCipherState); result != Cryptography::EncryptResult::Success)
		{
			reportDebugError("Could not call rekey function: {}", static_cast<int>(result));
			return RequestAnswers::LogicalError{ std::format("Could not call rekey function: {}", static_cast<int>(result)) };
		}

		Debug::Log::printDebug("Start sending files");

		FileTransferSendLogic::sendFiles(
			std::move(files),
			previouslySentBytes,
			commonRoot,
			socket,
			storageSentFiles,
			serverBinding.serverIdx,
			sendingCipherState,
			receivingCipherState
		);

		return Protocol::RequestAnswers::SendFiles{};
	}
} // namespace Requests
