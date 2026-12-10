// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/noise/noise_kk_handshake.h"
#include "common_shared/cryptography/primitives/hybrid_kem_functions.h"

TEST(CryptographyNoiseKKHandshake, roundtripTest)
{
	using namespace Noise::NoiseKK;

	const Cryptography::HybridKeypair initiatorStaticKeys = Cryptography::generateKeypair_hybrid();
	const Cryptography::HybridKeypair responderStaticKeys = Cryptography::generateKeypair_hybrid();

	Noise::InitiatorHandshakeState initiatorHandshakeState = initializeInitiator(initiatorStaticKeys, responderStaticKeys.publicKey());
	Noise::ResponderHandshakeState responderHandshakeState = initializeResponder(responderStaticKeys, initiatorStaticKeys.publicKey());

	std::array<std::byte, Message2ExpectedSize> messageBuffer = {};
	size_t initiatorCursor = 0;
	ASSERT_EQ(appendHandshakeMessage1(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);
	size_t responderCursor = 0;
	ASSERT_EQ(processHandshakeMessage1(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);

	responderCursor = 0;
	const auto result1 = appendHandshakeMessage2(std::move(responderHandshakeState), messageBuffer, responderCursor);
	initiatorCursor = 0;
	const auto result2 = processHandshakeMessage2(std::move(initiatorHandshakeState), messageBuffer, initiatorCursor);

	ASSERT_TRUE(std::holds_alternative<HandshakeResult>(result1));
	ASSERT_TRUE(std::holds_alternative<HandshakeResult>(result2));
	EXPECT_EQ(std::get<HandshakeResult>(result1).receivingCipherState.cipherKey, std::get<HandshakeResult>(result2).sendingCipherState.cipherKey);
	EXPECT_EQ(std::get<HandshakeResult>(result1).sendingCipherState.cipherKey, std::get<HandshakeResult>(result2).receivingCipherState.cipherKey);
}

TEST(CryptographyNoiseKKHandshake, tamperedMessage1Fails)
{
	using namespace Noise::NoiseKK;

	const Cryptography::HybridKeypair initiatorStaticKeys = Cryptography::generateKeypair_hybrid();
	const Cryptography::HybridKeypair responderStaticKeys = Cryptography::generateKeypair_hybrid();

	Noise::InitiatorHandshakeState initiatorHandshakeState = initializeInitiator(initiatorStaticKeys, responderStaticKeys.publicKey());
	Noise::ResponderHandshakeState responderHandshakeState = initializeResponder(responderStaticKeys, initiatorStaticKeys.publicKey());

	std::array<std::byte, Message2ExpectedSize> messageBuffer = {};
	size_t initiatorCursor = 0;
	ASSERT_EQ(appendHandshakeMessage1(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);
	messageBuffer[Cryptography::HybridPublicKeySize + 10] ^= std::byte{ 0x01 }; // tamper skem ciphertext
	size_t responderCursor = 0;
	const auto result = processHandshakeMessage1(responderHandshakeState, messageBuffer, responderCursor);
	EXPECT_TRUE(result.has_value());
}
