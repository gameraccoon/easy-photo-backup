// Copyright (C) Pavel Grebnev 2026, 2027
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <array>
#include <chrono>
#include <thread>
#include <vector>

#include "nsd/nsd_mocks.h"
#include "tests/random_helpers.h"
#include <gtest/gtest.h>

#include "common_shared/nsd/hidden_nsd/hidden_nsd_client.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"
#include "common_shared/nsd/simple_nsd/simple_nsd_server.h"

#include "client_shared/hidden_nsd_client_wrapper.h"
#include "client_shared/simple_nsd_client_wrapper.h"

class NsdClientWrappersTest : public testing::Test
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

	static std::array<std::byte, 18> makeServerPayload()
	{
		std::array<std::byte, 18> payload{};
		payload[0] = std::byte{ 1 }; // protocol version
		payload[1] = std::byte{ 7 }; // reserved
		fillWithTestRandomBytes(std::span(payload).subspan(2), getSessionRandomSeed() + 1);
		return payload;
	}

	static std::array<std::byte, 16> extractServerId(const std::array<std::byte, 18>& payload)
	{
		std::array<std::byte, 16> serverId{};
		std::copy(payload.begin() + 2, payload.end(), serverId.begin());
		return serverId;
	}
};

TEST_F(NsdClientWrappersTest, HiddenWrapper_RunDiscovery_FindsServerAndExtractsId)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	Cryptography::CipherKey encryptionKey;
	fillWithTestRandomBytes(encryptionKey, getSessionRandomSeed() + 1);
	constexpr uint16_t nsdPort = 5354;
	const std::array<std::byte, 18> payload = makeServerPayload();

	auto initHashesAndTagsFn = [&clientHash, &encryptionKey](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap, std::optional<uint32_t>& /*lastReadVersion*/) {
		clientHashes.push_back(clientHash.clone());
		encryptionKeys.push_back(encryptionKey.clone());
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [](std::vector<Cryptography::HashResult>& /*clientHashes*/, std::vector<Cryptography::CipherKey>& /*encryptionKeys*/, std::vector<uint32_t>& /*clientIndices*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/, std::optional<uint32_t>& /*lastReadVersion*/) {
	};

	const auto onNsdTagConsumedFn = [](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
	};

	auto serverThread = std::thread([serverSocket, &payload, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr const char* networkInterface = "0.0.0.0";
		constexpr uint16_t advertizedPort = 3456;
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			advertizedPort,
			std::span<const std::byte>(payload),
			initHashesAndTagsFn,
			updateClientHashesFn,
			onNsdTagConsumedFn
		);
	});

	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.emplace_back(clientHash.clone(), encryptionKey.clone(), 0);
	const std::vector<ServerConnectionInfo> results = HiddenNsdClientWrapper::runDiscovery(serverData, 1);

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	ASSERT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(results[0].address.toString(), "10.101.1.2:3456");
	EXPECT_EQ(results[0].serverId, extractServerId(payload));
}

TEST_F(NsdClientWrappersTest, SimpleWrapper_StartDiscovery_FindsServerAndExtractsId)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.3");
	constexpr uint16_t nsdPort = 5355;
	const std::array<std::byte, 18> payload = makeServerPayload();

	auto serverThread = std::thread([serverSocket, &payload] {
		constexpr const char* networkInterface = "0.0.0.0";
		constexpr uint16_t advertizedPort = 3456;
		constexpr const char* serviceName = "_easy-photo-backup._tcp";
		SimpleNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			advertizedPort,
			std::span<const std::byte>(payload),
			serviceName
		);
	});

	SimpleNsdClientWrapper wrapper;
	EXPECT_TRUE(wrapper.getDiscoveryResults().empty());
	wrapper.startDiscovery();

	std::vector<ServerConnectionInfo> results;
	for (int attempt = 0; attempt < 200 && results.empty(); ++attempt)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds{ 10 });
		results = wrapper.getDiscoveryResults();
	}

	wrapper.stopDiscovery();
	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	ASSERT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(results[0].address.toString(), "10.101.1.3:3456");
	EXPECT_EQ(results[0].serverId, extractServerId(payload));
}
