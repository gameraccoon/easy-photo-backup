// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <vector>

#include "tests/assert_helper.h"
#include <gtest/gtest.h>

#include "common_shared/network/protocol.h"

#include "server_shared/pairing_requests.h"

TEST(PairingRequests, PairId_ParseRequest_ReturnsPairWithRequestData)
{
	const std::vector<std::byte> requestData = { std::byte{ 0x11 }, std::byte{ 0x22 }, std::byte{ 0x33 } };

	const PairingRequests::RequestVariant request = PairingRequests::parseRequest(
		static_cast<std::byte>(Protocol::RequestId::Pair),
		requestData
	);

	ASSERT_TRUE(std::holds_alternative<PairingRequests::Pair>(request));
	EXPECT_EQ(std::get<PairingRequests::Pair>(request).firstMessage, requestData);
}

TEST(PairingRequests, PairId_ParseRequest_CopiesRequestData)
{
	std::vector<std::byte> requestData = { std::byte{ 0x11 }, std::byte{ 0x22 } };

	const PairingRequests::RequestVariant request = PairingRequests::parseRequest(
		static_cast<std::byte>(Protocol::RequestId::Pair),
		requestData
	);
	requestData[0] = std::byte{ 0xEE };

	ASSERT_TRUE(std::holds_alternative<PairingRequests::Pair>(request));
	EXPECT_EQ(std::get<PairingRequests::Pair>(request).firstMessage[0], std::byte{ 0x11 });
}

TEST(PairingRequests, PairIdWithEmptyData_ParseRequest_ReturnsEmptyPair)
{
	const PairingRequests::RequestVariant request = PairingRequests::parseRequest(
		static_cast<std::byte>(Protocol::RequestId::Pair),
		{}
	);

	ASSERT_TRUE(std::holds_alternative<PairingRequests::Pair>(request));
	EXPECT_TRUE(std::get<PairingRequests::Pair>(request).firstMessage.empty());
}

TEST(PairingRequests, SendFilesId_ParseRequest_ReturnsError)
{
	AssertHelper::ScopedAssertDisabler d{};

	const PairingRequests::RequestVariant request = PairingRequests::parseRequest(
		static_cast<std::byte>(Protocol::RequestId::SendFiles),
		{}
	);

	ASSERT_TRUE(std::holds_alternative<PairingRequests::RequestReadError>(request));
	EXPECT_FALSE(std::get<PairingRequests::RequestReadError>(request).err.empty());
}

TEST(PairingRequests, UnknownId_ParseRequest_ReturnsError)
{
	AssertHelper::ScopedAssertDisabler d{};

	const PairingRequests::RequestVariant request = PairingRequests::parseRequest(std::byte{ 0xFF }, {});

	ASSERT_TRUE(std::holds_alternative<PairingRequests::RequestReadError>(request));
	EXPECT_FALSE(std::get<PairingRequests::RequestReadError>(request).err.empty());
}
