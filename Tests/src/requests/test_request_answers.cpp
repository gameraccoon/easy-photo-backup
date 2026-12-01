// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <vector>

#include "tests/assert_helper.h"
#include <gtest/gtest.h>

#include "common_shared/network/utils.h"

#include "server_shared/request_answers.h"

class RequestAnswersTest : public testing::Test
{
protected:
	void TearDown() override
	{
		Network::gSendTestMock = nullptr;
		Network::gRecvTestMock = nullptr;
		Network::gTestDisableRealSockets = false;
	}
};

TEST_F(RequestAnswersTest, SendRequestAnswer_UnsupportedProtocolVersion_SendsExpectedBytes)
{
	constexpr Network::RawSocket socket = 42;
	Network::RawSocket sentSocket = 0;
	std::vector<std::byte> sentData;

	Network::gSendTestMock = [&sentSocket, &sentData](Network::RawSocket mockSocket, const char* buffer, int dataSize, int /*flags*/) -> int {
		sentSocket = mockSocket;
		sentData.assign(reinterpret_cast<const std::byte*>(buffer), reinterpret_cast<const std::byte*>(buffer) + dataSize);
		return dataSize;
	};

	RequestAnswers::RequestAnswer answer = RequestAnswers::UnsupportedProtocolVersion{
		.firstSupportedProtocolVersion = 2,
		.lastSupportedProtocolVersion = 5,
	};
	const std::optional<std::string> sendResult = RequestAnswers::sendRequestAnswer(socket, std::move(answer));

	EXPECT_FALSE(sendResult.has_value());
	EXPECT_EQ(sentSocket, socket);
	EXPECT_EQ(sentData, (std::vector<std::byte>{
							std::byte{ static_cast<uint8_t>(Protocol::RequestAnswerId::UnsupportedProtocolVersion) },
							std::byte{ 0 },
							std::byte{ 2 },
							std::byte{ 0 },
							std::byte{ 5 },
						}));
}

TEST_F(RequestAnswersTest, SendRequestAnswer_ZeroVersions_SendsZeroValues)
{
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		return dataSize;
	};

	RequestAnswers::RequestAnswer answer = RequestAnswers::UnsupportedProtocolVersion{};
	const std::optional<std::string> sendResult = RequestAnswers::sendRequestAnswer(1, std::move(answer));

	EXPECT_FALSE(sendResult.has_value());
}

TEST_F(RequestAnswersTest, SendRequestAnswer_SendFails_ReturnsError)
{
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return -1;
	};

	RequestAnswers::RequestAnswer answer = RequestAnswers::UnsupportedProtocolVersion{};
	const std::optional<std::string> sendResult = RequestAnswers::sendRequestAnswer(1, std::move(answer));

	ASSERT_TRUE(sendResult.has_value());
	EXPECT_FALSE(sendResult->empty());
}

TEST_F(RequestAnswersTest, SendRequestAnswer_PartialSend_ReturnsError)
{
	AssertHelper::ScopedAssertDisabler d{};
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		return dataSize - 1;
	};

	RequestAnswers::RequestAnswer answer = RequestAnswers::UnsupportedProtocolVersion{};
	const std::optional<std::string> sendResult = RequestAnswers::sendRequestAnswer(1, std::move(answer));

	ASSERT_TRUE(sendResult.has_value());
	EXPECT_FALSE(sendResult->empty());
}
