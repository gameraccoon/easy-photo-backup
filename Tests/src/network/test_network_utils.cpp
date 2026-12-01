// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <cstring>
#include <string>
#include <vector>

#include "tests/assert_helper.h"
#include <gtest/gtest.h>

#include "common_shared/network/raw_sockets.h"
#include "common_shared/network/utils.h"

class NetworkUtilsTest : public testing::Test
{
protected:
	void TearDown() override
	{
		Network::gSendTestMock = nullptr;
		Network::gRecvTestMock = nullptr;
		Network::gTestDisableRealSockets = false;
	}
};

TEST_F(NetworkUtilsTest, ParseAddress_NullAddress_ReturnsError)
{
	const std::variant<Network::NetworkAddress, std::string> result = Network::parseAddress(nullptr, 0);

	ASSERT_TRUE(std::holds_alternative<std::string>(result));
	EXPECT_FALSE(std::get<std::string>(result).empty());
}

TEST_F(NetworkUtilsTest, ParseAddress_Ipv4Address_ReturnsAddress)
{
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(8080);
	ASSERT_EQ(inet_pton(AF_INET, "127.0.0.1", &address.sin_addr), 1);

	const std::variant<Network::NetworkAddress, std::string> result = Network::parseAddress(&address, sizeof(address));

	ASSERT_TRUE(std::holds_alternative<Network::NetworkAddress>(result));
	const Network::NetworkAddress& parsedAddress = std::get<Network::NetworkAddress>(result);
	EXPECT_EQ(parsedAddress.ip, "127.0.0.1");
	EXPECT_EQ(parsedAddress.port, 8080);
	EXPECT_EQ(parsedAddress.addressType, Network::AddressType::IpV4);
}

TEST_F(NetworkUtilsTest, Send_MockAcceptsData_ReturnsNoError)
{
	constexpr Network::RawSocket socket = 42;
	const std::array<std::byte, 3> data = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 } };
	Network::RawSocket sentSocket = 0;
	std::vector<std::byte> sentData;

	Network::gSendTestMock = [&sentSocket, &sentData](Network::RawSocket mockSocket, const char* buffer, int dataSize, int /*flags*/) -> int {
		sentSocket = mockSocket;
		sentData.assign(reinterpret_cast<const std::byte*>(buffer), reinterpret_cast<const std::byte*>(buffer) + dataSize);
		return dataSize;
	};

	const std::optional<std::string> result = Network::send(socket, data);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(sentSocket, socket);
	EXPECT_EQ(sentData, std::vector<std::byte>(data.begin(), data.end()));
}

TEST_F(NetworkUtilsTest, Send_MockFails_ReturnsError)
{
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return -1;
	};

	const std::optional<std::string> result = Network::send(1, {});

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, Send_MockSendsZeroBytes_ReturnsError)
{
	AssertHelper::ScopedAssertDisabler d{};
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return 0;
	};

	const std::optional<std::string> result = Network::send(1, {});

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, Recv_RequestedBytesReceived_ReturnsNoError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* mockBuffer, int dataSize, int /*flags*/) -> int {
		for (int i = 0; i < dataSize; ++i)
		{
			mockBuffer[i] = static_cast<char>(i + 1);
		}
		return dataSize;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(receivedBytes, size_t{ 2 });
	EXPECT_EQ(buffer[0], std::byte{ 1 });
	EXPECT_EQ(buffer[1], std::byte{ 2 });
	EXPECT_EQ(buffer[2], std::byte{ 0 });
}

TEST_F(NetworkUtilsTest, Recv_ReadOnceUpToBufferSize_ReturnsReceivedData)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* mockBuffer, int /*dataSize*/, int /*flags*/) -> int {
		mockBuffer[0] = 0x11;
		mockBuffer[1] = 0x22;
		return 2;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, -1, receivedBytes);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(receivedBytes, size_t{ 2 });
	EXPECT_EQ(buffer[0], std::byte{ 0x11 });
	EXPECT_EQ(buffer[1], std::byte{ 0x22 });
}

TEST_F(NetworkUtilsTest, Recv_InvalidBytesToRead_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	size_t receivedBytes = 123;

	EXPECT_TRUE(Network::recv(1, buffer, 0, receivedBytes).has_value());
	EXPECT_TRUE(Network::recv(1, buffer, -2, receivedBytes).has_value());
	EXPECT_TRUE(Network::recv(1, buffer, 5, receivedBytes).has_value());
}

TEST_F(NetworkUtilsTest, Recv_MockFails_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return -1;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, Recv_MockSendsZeroBytes_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return 0;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, Recv_MoreBytesThanRequested_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		return dataSize + 1;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}
