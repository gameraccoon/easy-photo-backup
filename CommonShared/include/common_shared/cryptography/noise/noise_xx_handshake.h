// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <optional>
#include <variant>

#include "common_shared/cryptography/noise/handshake_types.h"

namespace Noise::NoiseXX
{
	using namespace Cryptography;

	inline const char* ProtocolName = "Noise_XX_25519+MLKEM768_ChaChaPoly_BLAKE2b";

	struct HandshakeResult
	{
		HybridPublicKey remoteStaticKey;
		HashResult chainingKey;
		// this can include more data which is omitted because this application doesn't use it
	};

	// initialization
	[[nodiscard]] InitiatorHandshakeState initializeInitiator(const HybridKeypair& staticKeys) noexcept;
	[[nodiscard]] ResponderHandshakeState initializeResponder(const HybridKeypair& staticKeys) noexcept;

	// message 1
	const size_t Message1ExpectedSize = HybridPublicKeySize;
	using AppendHandshakeMessage1Result = std::optional<MessageWriteError>;
	using ProcessHandshakeMessage1Result = std::optional<MessageReadError>;

	// -> e
	[[nodiscard]] AppendHandshakeMessage1Result appendHandshakeMessage1(InitiatorHandshakeState& handshakeState, const std::span<std::byte> outMessageBuffer, size_t& inOutCursor) noexcept;
	[[nodiscard]] ProcessHandshakeMessage1Result processHandshakeMessage1(ResponderHandshakeState& handshakeState, const std::span<const std::byte> messageData, size_t& inOutCursor) noexcept;

	// message 2
	const size_t Message2ExpectedSize = HybridPublicKeySize + MlKem768CiphertextSize + (HybridPublicKeySize + CipherAuthDataSize) + CipherAuthDataSize;
	using AppendHandshakeMessage2Result = std::optional<MessageWriteError>;
	using ProcessHandshakeMessage2Result = std::optional<MessageReadError>;

	// <- e, ee, ekem, s, es
	[[nodiscard]] AppendHandshakeMessage2Result appendHandshakeMessage2(ResponderHandshakeState& state, const std::span<std::byte> outMessageBuffer, size_t& inOutCursor) noexcept;
	[[nodiscard]] ProcessHandshakeMessage2Result processHandshakeMessage2(InitiatorHandshakeState& state, const std::span<const std::byte> messageData, size_t& inOutCursor) noexcept;

	// message 3
	const size_t Message3ExpectedSize = (HybridPublicKeySize + CipherAuthDataSize) + (MlKem768CiphertextSize + CipherAuthDataSize) + CipherAuthDataSize;
	using AppendHandshakeMessage3Result = std::optional<MessageWriteError>;
	using ProcessHandshakeMessage3Result = std::optional<MessageReadError>;

	// -> s, se, skem
	[[nodiscard]] AppendHandshakeMessage3Result appendHandshakeMessage3(InitiatorHandshakeState& state, const std::span<std::byte> outMessageBuffer, size_t& inOutCursor) noexcept;
	[[nodiscard]] ProcessHandshakeMessage3Result processHandshakeMessage3(ResponderHandshakeState& state, const std::span<const std::byte> messageData, size_t& inOutCursor) noexcept;

	// message 4
	const size_t Message4ExpectedSize = (MlKem768CiphertextSize + CipherAuthDataSize) + CipherAuthDataSize;
	using AppendHandshakeMessage4Result = std::variant<MessageWriteError, HandshakeResult>;
	using ProcessHandshakeMessage4Result = std::variant<MessageReadError, HandshakeResult>;

	// <- skem
	[[nodiscard]] AppendHandshakeMessage4Result appendHandshakeMessage4(ResponderHandshakeState&& state, const std::span<std::byte> outMessageBuffer, size_t& inOutCursor) noexcept;
	[[nodiscard]] ProcessHandshakeMessage4Result processHandshakeMessage4(InitiatorHandshakeState&& state, const std::span<const std::byte> messageData, size_t& inOutCursor) noexcept;
} // namespace Noise::NoiseXX
