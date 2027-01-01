// Copyright (C) Pavel Grebnev 2026, 2027
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "nsd/nsd_mocks.h"
#include "tests/assert_helper.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/network/utils.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"
#include "common_shared/nsd/simple_nsd/simple_nsd_client.h"
#include "common_shared/nsd/simple_nsd/simple_nsd_server.h"

class NsdServerValidationTest : public testing::Test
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

	static bool isSetupError(const SimpleNsdServer::ListenResult& result)
	{
		return std::holds_alternative<SimpleNsdServer::SetupError>(result);
	}

	static bool isSetupError(const HiddenNsdServer::ListenResult& result)
	{
		return std::holds_alternative<HiddenNsdServer::SetupError>(result);
	}
};

TEST_F(NsdServerValidationTest, NullServiceIdentifier_SetUpSimpleNsdListenServer_ReturnsSetupError)
{
	const Network::RawSocket socket = mocks.openListenServerSocket("10.101.1.2");

	const SimpleNsdServer::ListenResult result = SimpleNsdServer::listen(
		socket,
		Network::AddressType::IpV4,
		"0.0.0.0",
		5354,
		3456,
		{},
		nullptr
	);

	ASSERT_TRUE(isSetupError(result));
	EXPECT_NE(std::get<SimpleNsdServer::SetupError>(result).error.find("nullptr"), std::string::npos);
}

TEST_F(NsdServerValidationTest, TooLongServiceIdentifier_SetUpSimpleNsdListenServer_ReturnsSetupError)
{
	const Network::RawSocket socket = mocks.openListenServerSocket("10.101.1.2");
	const std::string serviceIdentifier(1100, 'a');

	AssertHelper::ScopedAssertDisabler assertDisabler{};
	const SimpleNsdServer::ListenResult result = SimpleNsdServer::listen(
		socket,
		Network::AddressType::IpV4,
		"0.0.0.0",
		5354,
		3456,
		{},
		serviceIdentifier.c_str()
	);

	ASSERT_TRUE(isSetupError(result));
	EXPECT_NE(std::get<SimpleNsdServer::SetupError>(result).error.find("too long"), std::string::npos);
}

TEST_F(NsdServerValidationTest, TooBigExtraData_SetUpSimpleNsdListenServer_ReturnsSetupError)
{
	const Network::RawSocket socket = mocks.openListenServerSocket("10.101.1.2");
	const std::vector<std::byte> extraData(65531);

	AssertHelper::ScopedAssertDisabler assertDisabler{};
	const SimpleNsdServer::ListenResult result = SimpleNsdServer::listen(
		socket,
		Network::AddressType::IpV4,
		"0.0.0.0",
		5354,
		3456,
		extraData,
		"service"
	);

	ASSERT_TRUE(isSetupError(result));
	EXPECT_NE(std::get<SimpleNsdServer::SetupError>(result).error.find("too big"), std::string::npos);
}

TEST_F(NsdServerValidationTest, TooBigExtraData_SetUpHiddenNsdListenServer_ReturnsSetupError)
{
	const Network::RawSocket socket = mocks.openListenServerSocket("10.101.1.2");
	const std::vector<std::byte> extraData(65531);

	auto initHashesAndTagsFn = [](int32_t /*lastPeriodIndex*/, HiddenNsdServer::ClientHashes& /*clientHashes*/, HiddenNsdServer::ClientEncryptionKeys& /*encryptionKeys*/, HiddenNsdServer::ClientHashIds& /*clientHashIds*/, Cryptography::IdentificationTagMap& /*tagMap*/, std::optional<uint32_t>& /*lastReadVersion*/) {
	};
	auto updateHashesFn = [](HiddenNsdServer::ClientHashes& /*clientHashes*/, HiddenNsdServer::ClientEncryptionKeys& /*encryptionKeys*/, HiddenNsdServer::ClientHashIds& /*clientHashIds*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/, std::optional<uint32_t>& /*lastReadVersion*/) {
	};
	auto onTagConsumedFn = [](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
	};

	AssertHelper::ScopedAssertDisabler assertDisabler{};
	const HiddenNsdServer::ListenResult result = HiddenNsdServer::listen(
		socket,
		Network::AddressType::IpV4,
		"0.0.0.0",
		5354,
		3456,
		extraData,
		initHashesAndTagsFn,
		updateHashesFn,
		onTagConsumedFn
	);

	ASSERT_TRUE(isSetupError(result));
	EXPECT_NE(std::get<HiddenNsdServer::SetupError>(result).error.find("too big"), std::string::npos);
}

TEST_F(NsdServerValidationTest, NullServiceIdentifier_SetUpHiddenNsdListenServer_ReturnsErrorWithoutReportingResults)
{
	const std::atomic_bool stopSignal{ false };
	bool resultFunctionCalled = false;

	AssertHelper::ScopedAssertDisabler assertDisabler{};
	const SimpleNsdClient::ListenResult result = SimpleNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		5354,
		0.1f,
		nullptr,
		stopSignal,
		[&resultFunctionCalled](NsdUtils::DiscoveryResult&& /*result*/) {
			resultFunctionCalled = true;
		}
	);

	ASSERT_TRUE(result.has_value());
	EXPECT_NE(result->find("nullptr"), std::string::npos);
	EXPECT_FALSE(resultFunctionCalled);
}
