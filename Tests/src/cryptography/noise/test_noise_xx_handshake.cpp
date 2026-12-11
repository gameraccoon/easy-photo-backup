// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/noise/noise_xx_handshake.h"
#include "common_shared/cryptography/primitives/hybrid_kem_functions.h"

TEST(CryptographyNoiseXXHandshake, roundtripTest)
{
	using namespace Noise::NoiseXX;

	const Cryptography::HybridKeypair initiatorStaticKeys = Cryptography::generateKeypair_hybrid();
	const Cryptography::HybridKeypair responderStaticKeys = Cryptography::generateKeypair_hybrid();

	Noise::InitiatorHandshakeState initiatorHandshakeState = initializeInitiator(initiatorStaticKeys);
	Noise::ResponderHandshakeState responderHandshakeState = initializeResponder(responderStaticKeys);

	std::array<std::byte, Message2ExpectedSize> messageBuffer = {};
	size_t initiatorCursor = 0;
	ASSERT_EQ(appendHandshakeMessage1(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);
	size_t responderCursor = 0;
	ASSERT_EQ(processHandshakeMessage1(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);

	responderCursor = 0;
	ASSERT_EQ(appendHandshakeMessage2(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);
	initiatorCursor = 0;
	ASSERT_EQ(processHandshakeMessage2(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);

	initiatorCursor = 0;
	const auto result1 = appendHandshakeMessage3(initiatorHandshakeState, messageBuffer, initiatorCursor);
	responderCursor = 0;
	const auto result2 = processHandshakeMessage3(responderHandshakeState, messageBuffer, responderCursor);

	ASSERT_EQ(result1, std::nullopt);
	ASSERT_EQ(result2, std::nullopt);

	responderCursor = 0;
	const auto result3 = appendHandshakeMessage4(std::move(responderHandshakeState), messageBuffer, responderCursor);
	initiatorCursor = 0;
	const auto result4 = processHandshakeMessage4(std::move(initiatorHandshakeState), messageBuffer, initiatorCursor);

	ASSERT_TRUE(std::holds_alternative<HandshakeResult>(result3));
	ASSERT_TRUE(std::holds_alternative<HandshakeResult>(result4));
	EXPECT_EQ(std::get<HandshakeResult>(result3).chainingKey, std::get<HandshakeResult>(result4).chainingKey);
	EXPECT_EQ(initiatorStaticKeys.publicKey(), std::get<HandshakeResult>(result3).remoteStaticKey);
	EXPECT_EQ(std::get<HandshakeResult>(result4).remoteStaticKey, responderStaticKeys.publicKey());
}

TEST(CryptographyNoiseXXHandshake, tamperedMessage2Fails)
{
	using namespace Noise::NoiseXX;

	const Cryptography::HybridKeypair initiatorStaticKeys = Cryptography::generateKeypair_hybrid();
	const Cryptography::HybridKeypair responderStaticKeys = Cryptography::generateKeypair_hybrid();

	Noise::InitiatorHandshakeState initiatorHandshakeState = initializeInitiator(initiatorStaticKeys);
	Noise::ResponderHandshakeState responderHandshakeState = initializeResponder(responderStaticKeys);

	std::array<std::byte, Message2ExpectedSize> messageBuffer = {};
	size_t initiatorCursor = 0;
	ASSERT_EQ(appendHandshakeMessage1(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);
	size_t responderCursor = 0;
	ASSERT_EQ(processHandshakeMessage1(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);

	responderCursor = 0;
	ASSERT_EQ(appendHandshakeMessage2(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);
	messageBuffer[Cryptography::HybridPublicKeySize + 5] ^= std::byte{ 0x01 }; // tamper ekem ciphertext
	initiatorCursor = 0;
	const auto result = processHandshakeMessage2(initiatorHandshakeState, messageBuffer, initiatorCursor);
	EXPECT_TRUE(result.has_value());
}

TEST(CryptographyNoiseXXHandshake, tamperedMessage4Fails)
{
	using namespace Noise::NoiseXX;

	const Cryptography::HybridKeypair initiatorStaticKeys = Cryptography::generateKeypair_hybrid();
	const Cryptography::HybridKeypair responderStaticKeys = Cryptography::generateKeypair_hybrid();

	Noise::InitiatorHandshakeState initiatorHandshakeState = initializeInitiator(initiatorStaticKeys);
	Noise::ResponderHandshakeState responderHandshakeState = initializeResponder(responderStaticKeys);

	std::array<std::byte, Message2ExpectedSize> messageBuffer = {};
	size_t initiatorCursor = 0;
	ASSERT_EQ(appendHandshakeMessage1(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);
	size_t responderCursor = 0;
	ASSERT_EQ(processHandshakeMessage1(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);

	responderCursor = 0;
	ASSERT_EQ(appendHandshakeMessage2(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);
	initiatorCursor = 0;
	ASSERT_EQ(processHandshakeMessage2(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);

	initiatorCursor = 0;
	ASSERT_EQ(appendHandshakeMessage3(initiatorHandshakeState, messageBuffer, initiatorCursor), std::nullopt);
	responderCursor = 0;
	ASSERT_EQ(processHandshakeMessage3(responderHandshakeState, messageBuffer, responderCursor), std::nullopt);

	responderCursor = 0;
	ASSERT_TRUE(std::holds_alternative<HandshakeResult>(appendHandshakeMessage4(std::move(responderHandshakeState), messageBuffer, responderCursor)));
	messageBuffer[0] ^= std::byte{ 0x01 }; // tamper skem ciphertext
	initiatorCursor = 0;
	const auto result = processHandshakeMessage4(std::move(initiatorHandshakeState), messageBuffer, initiatorCursor);
	EXPECT_TRUE(std::holds_alternative<Noise::MessageReadError>(result));
}
