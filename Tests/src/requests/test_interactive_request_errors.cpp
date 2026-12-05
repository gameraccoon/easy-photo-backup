// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <array>
#include <vector>

#include "tests/assert_helper.h"
#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/noise/noise_kk_handshake.h"
#include "common_shared/cryptography/noise/noise_xx_handshake.h"
#include "common_shared/cryptography/utils/random.h"

#include "client_shared/pairing_interactive_request.h"

#include "server_shared/encrypted_requests.h"
#include "server_shared/pairing_interactive_request.h"

class InteractiveRequestErrorsTest : public testing::Test
{
protected:
	void TearDown() override
	{
		Network::gSendTestMock = nullptr;
		Network::gRecvTestMock = nullptr;
	}

	static ServerConfigStorage::ClientBinding makeRandomClientBinding()
	{
		ServerConfigStorage::ClientBinding binding;
		Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		Cryptography::fillWithRandomBytes(binding.staticKeys.publicKey);
		Cryptography::fillWithRandomBytes(binding.staticKeys.secretKey);
		return binding;
	}
};

TEST_F(InteractiveRequestErrorsTest, WrongMessageSize_ProcessPairingInteractiveRequest_ReturnsNullopt)
{
	AssertHelper::ScopedAssertDisabler d{};

	const std::array<std::byte, 3> firstMessage = {};
	EXPECT_FALSE(Requests::processPairingInteractiveRequest(firstMessage, 1).has_value());
}

TEST_F(InteractiveRequestErrorsTest, GarbageMessage_ProcessPairingInteractiveRequest_ReturnsNullopt)
{
	AssertHelper::ScopedAssertDisabler d{};

	const std::vector<std::byte> firstMessage(Noise::NoiseXX::Message1ExpectedSize, std::byte{ 0 });
	EXPECT_FALSE(Requests::processPairingInteractiveRequest(firstMessage, 1).has_value());
}

TEST_F(InteractiveRequestErrorsTest, MockFailingSend_SendAndProcessPairingInteractiveRequest_ReturnsErrorNoHandling)
{
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return -1;
	};

	AssertHelper::ScopedAssertDisabler d{};
	const RequestAnswers::RequestAnswer answer = Requests::sendAndProcessPairingInteractiveRequest(1);

	EXPECT_TRUE(std::holds_alternative<RequestAnswers::ErrorNoHandling>(answer));
}

TEST_F(InteractiveRequestErrorsTest, SendAndProcessPairingInteractiveRequest_RecvFails_ReturnsErrorNoHandling)
{
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		return dataSize;
	};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return -1;
	};

	AssertHelper::ScopedAssertDisabler d{};
	const RequestAnswers::RequestAnswer answer = Requests::sendAndProcessPairingInteractiveRequest(1);

	EXPECT_TRUE(std::holds_alternative<RequestAnswers::ErrorNoHandling>(answer));
}

TEST_F(InteractiveRequestErrorsTest, UnknownAnswerId_SendAndProcessPairingInteractiveRequest_ReturnsErrorNoHandling)
{
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		return dataSize;
	};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* buffer, int dataSize, int /*flags*/) -> int {
		std::fill(buffer, buffer + dataSize, '\0');
		return dataSize;
	};

	AssertHelper::ScopedAssertDisabler d{};
	const RequestAnswers::RequestAnswer answer = Requests::sendAndProcessPairingInteractiveRequest(1);

	EXPECT_TRUE(std::holds_alternative<RequestAnswers::ErrorNoHandling>(answer));
}

TEST_F(InteractiveRequestErrorsTest, WrongMessageSize_ProcessHandshakeAndParseRequest_ReturnsReadError)
{
	const ServerConfigStorage::ClientBinding binding = makeRandomClientBinding();

	AssertHelper::ScopedAssertDisabler d{};
	Noise::CipherStateSending sendingState;
	Noise::CipherStateReceiving receivingState;
	const EncryptedRequests::RequestVariant result = EncryptedRequests::processHandshakeAndParseRequest(std::span<const std::byte>{}, 1, binding, sendingState, receivingState);

	EXPECT_TRUE(std::holds_alternative<EncryptedRequests::RequestReadError>(result));
}

TEST_F(InteractiveRequestErrorsTest, GarbageMessage_ProcessHandshakeAndParseRequest_ReturnsReadError)
{
	const ServerConfigStorage::ClientBinding binding = makeRandomClientBinding();

	AssertHelper::ScopedAssertDisabler d{};
	Noise::CipherStateSending sendingState;
	Noise::CipherStateReceiving receivingState;
	const std::vector<std::byte> firstMessage(Noise::NoiseKK::Message1ExpectedSize, std::byte{ 0 });
	const EncryptedRequests::RequestVariant result = EncryptedRequests::processHandshakeAndParseRequest(firstMessage, 1, binding, sendingState, receivingState);

	EXPECT_TRUE(std::holds_alternative<EncryptedRequests::RequestReadError>(result));
}
