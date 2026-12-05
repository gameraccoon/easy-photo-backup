// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "nsd/nsd_mocks.h"
#include <gtest/gtest.h>

#include "common_shared/network/utils.h"
#include "common_shared/nsd/nsd_utils.h"
#include "common_shared/nsd/nsd_utils_internal.h"
#include "common_shared/nsd/simple_nsd/simple_nsd_client.h"
#include "common_shared/serialization/number_serialization.h"

class NsdClientAnswerValidationTest : public testing::Test
{
protected:
	NsdTestMocks mocks;

	void SetUp() override
	{
		mocks.setUp();
	}

	void TearDown() override
	{
		mocks.tearDown();
	}

	static std::vector<std::byte> buildAnswer(std::byte protocolVersion, uint16_t port, std::span<const std::byte> extraData)
	{
		std::vector<std::byte> answer;
		Serialization::appendByte(answer, protocolVersion);
		Serialization::appendUint16(answer, static_cast<uint16_t>(extraData.size()));
		Serialization::appendUint16(answer, port);
		answer.insert(answer.end(), extraData.begin(), extraData.end());

		const uint16_t checksum = NsdInternalUtils::checksum16v1(std::span<const std::byte>(answer).subspan(3));
		Serialization::appendUint16(answer, checksum);
		return answer;
	}

	static std::optional<std::string> runDiscoveryWithAnswer(std::vector<std::byte> answer, bool& outReported)
	{
		std::atomic_bool stopSignal{ false };

		NsdInternalUtils::gRecvAnswerMock = [&stopSignal, answer = std::move(answer)](Network::RawSocket /*socket*/, std::span<std::byte> buffer, NsdInternalUtils::NetworkAddressKey& /*outNetAddress*/) mutable -> int {
			stopSignal.store(true, std::memory_order::relaxed);
			const size_t bytesToCopy = std::min(buffer.size(), answer.size());
			std::copy_n(answer.begin(), bytesToCopy, buffer.begin());
			return static_cast<int>(bytesToCopy);
		};

		return SimpleNsdClient::processServiceDiscoveryThread(
			Network::AddressType::IpV4,
			5354,
			1000.0f,
			"_easy-photo-backup._tcp",
			stopSignal,
			[&outReported](NsdUtils::DiscoveryResult&& /*result*/) {
				outReported = true;
			}
		);
	}
};

TEST_F(NsdClientAnswerValidationTest, TooShortAnswer_RoundtripDiscoveryRequest_IsIgnored)
{
	bool reported = false;
	const std::optional<std::string> result = runDiscoveryWithAnswer({ std::byte{ 0x01 } }, reported);

	EXPECT_FALSE(result.has_value());
	EXPECT_FALSE(reported);
}

TEST_F(NsdClientAnswerValidationTest, UnsupportedProtocolVersion_RoundtripDiscoveryRequest_IsIgnored)
{
	bool reported = false;
	const std::optional<std::string> result = runDiscoveryWithAnswer(buildAnswer(std::byte{ 0x02 }, 3456, {}), reported);

	EXPECT_FALSE(result.has_value());
	EXPECT_FALSE(reported);
}

TEST_F(NsdClientAnswerValidationTest, ExtraDataLengthMismatch_RoundtripDiscoveryRequest_IsIgnored)
{
	std::vector<std::byte> answer;
	Serialization::appendByte(answer, std::byte{ 0x01 });
	Serialization::appendUint16(answer, 5); // claims 5 bytes of extra data
	Serialization::appendUint16(answer, 3456);
	Serialization::appendUint16(answer, 0); // checksum, but the message is shorter than claimed

	bool reported = false;
	const std::optional<std::string> result = runDiscoveryWithAnswer(std::move(answer), reported);

	EXPECT_FALSE(result.has_value());
	EXPECT_FALSE(reported);
}

TEST_F(NsdClientAnswerValidationTest, BadChecksum_RoundtripDiscoveryRequest_IsIgnored)
{
	std::vector<std::byte> answer = buildAnswer(std::byte{ 0x01 }, 3456, {});
	answer.back() ^= std::byte{ 0xFF };

	bool reported = false;
	const std::optional<std::string> result = runDiscoveryWithAnswer(std::move(answer), reported);

	EXPECT_FALSE(result.has_value());
	EXPECT_FALSE(reported);
}
