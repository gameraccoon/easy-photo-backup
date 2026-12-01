// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <string>

#include <gtest/gtest.h>

#include "common_shared/network/utils.h"

TEST(NetworkAddress, FromString_ValidIpv4_ReturnsAddress)
{
	const std::optional<Network::NetworkAddress> address = Network::NetworkAddress::fromString("127.0.0.1:8080");

	ASSERT_TRUE(address.has_value());
	EXPECT_EQ(address->ip, "127.0.0.1");
	EXPECT_EQ(address->port, 8080);
	EXPECT_EQ(address->addressType, Network::AddressType::IpV4);
}

TEST(NetworkAddress, FromString_ZeroPort_ReturnsAddressWithZeroPort)
{
	const std::optional<Network::NetworkAddress> address = Network::NetworkAddress::fromString("0.0.0.0:0");

	ASSERT_TRUE(address.has_value());
	EXPECT_EQ(address->ip, "0.0.0.0");
	EXPECT_EQ(address->port, 0);
	EXPECT_EQ(address->addressType, Network::AddressType::IpV4);
}

TEST(NetworkAddress, FromString_MissingPort_ReturnsNone)
{
	EXPECT_FALSE(Network::NetworkAddress::fromString("127.0.0.1").has_value());
}

TEST(NetworkAddress, FromString_EmptyPort_ReturnsNone)
{
	EXPECT_FALSE(Network::NetworkAddress::fromString("127.0.0.1:").has_value());
}

TEST(NetworkAddress, FromString_NonNumericPort_ReturnsNone)
{
	EXPECT_FALSE(Network::NetworkAddress::fromString("127.0.0.1:http").has_value());
}

TEST(NetworkAddress, FromString_PortWithTrailingCharacters_ReturnsNone)
{
	EXPECT_FALSE(Network::NetworkAddress::fromString("127.0.0.1:80a").has_value());
}

TEST(NetworkAddress, FromString_InvalidIp_ReturnsNone)
{
	EXPECT_FALSE(Network::NetworkAddress::fromString("not-an-ip:80").has_value());
	EXPECT_FALSE(Network::NetworkAddress::fromString("999.1.1.1:80").has_value());
	EXPECT_FALSE(Network::NetworkAddress::fromString(":80").has_value());
}

TEST(NetworkAddress, ToString_Address_ReturnsIpAndPort)
{
	const Network::NetworkAddress address{
		.ip = "192.168.1.10",
		.port = 4242,
		.addressType = Network::AddressType::IpV4,
	};

	EXPECT_EQ(address.toString(), "192.168.1.10:4242");
}

TEST(NetworkAddress, FromStringAndToString_Roundtrip)
{
	const std::optional<Network::NetworkAddress> address = Network::NetworkAddress::fromString("10.20.30.40:6553");

	ASSERT_TRUE(address.has_value());
	EXPECT_EQ(address->toString(), "10.20.30.40:6553");

	const std::optional<Network::NetworkAddress> reparsedAddress = Network::NetworkAddress::fromString(address->toString());
	ASSERT_TRUE(reparsedAddress.has_value());
	EXPECT_EQ(reparsedAddress->ip, address->ip);
	EXPECT_EQ(reparsedAddress->port, address->port);
	EXPECT_EQ(reparsedAddress->addressType, address->addressType);
}
