// Copyright (C) Pavel Grebnev 2026, 2027
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/cryptography/utils/random.h"

#include "server_shared/nsd_client_hashes.h"
#include "server_shared/server_storage.h"

class NsdClientHashesTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_nsd_client_hashes";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	static ServerConfigStorage::ClientBinding makeBinding()
	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "client";
		Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.nsdEncryptionKey);
		Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		return binding;
	}
};

TEST_F(NsdClientHashesTest, Updater_ClientAddedAfterInitialLoad_ReportsNewClient)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ServerConfigStorage::ClientBinding firstBinding = makeBinding();
	const Cryptography::HashResult firstNsdHash = firstBinding.nsdIdentificationHash.clone();
	const Cryptography::CipherKey firstEncryptionKey = firstBinding.nsdEncryptionKey.clone();
	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage->addConfirmedClientBinding(std::move(firstBinding));
	ASSERT_TRUE(firstIdx.has_value());

	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage);

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientHashIds clientIndices;
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;

	std::optional<uint32_t> lastReadBindingVersion;
	updater(clientHashes, encryptionKeys, clientIndices, numAddedClients, clientsToRemove, lastReadBindingVersion);
	EXPECT_EQ(numAddedClients, size_t{ 1 });
	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 1 });
	ASSERT_EQ(clientIndices.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *firstIdx);
	EXPECT_EQ(clientHashes[0], firstNsdHash);
	EXPECT_EQ(encryptionKeys[0], firstEncryptionKey);
	EXPECT_TRUE(clientsToRemove.empty());

	ServerConfigStorage::ClientBinding secondBinding = makeBinding();
	const Cryptography::HashResult secondNsdHash = secondBinding.nsdIdentificationHash.clone();
	const Cryptography::CipherKey seciondEncryptionKey = secondBinding.nsdEncryptionKey.clone();
	const std::optional<ServerConfigStorage::ConnectionIdx> secondIdx = storage->addConfirmedClientBinding(std::move(secondBinding));
	ASSERT_TRUE(secondIdx.has_value());

	updater(clientHashes, encryptionKeys, clientIndices, numAddedClients, clientsToRemove, lastReadBindingVersion);
	EXPECT_EQ(numAddedClients, size_t{ 1 });
	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 2 });
	EXPECT_EQ(clientIndices[1], *secondIdx);
	EXPECT_EQ(clientHashes[1], secondNsdHash);
	EXPECT_EQ(encryptionKeys[1], seciondEncryptionKey);
	EXPECT_TRUE(clientsToRemove.empty());
}

TEST_F(NsdClientHashesTest, Updater_ClientRemoved_ReportsIndexToRemove)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage->addConfirmedClientBinding(makeBinding());
	const std::optional<ServerConfigStorage::ConnectionIdx> secondIdx = storage->addConfirmedClientBinding(makeBinding());
	ASSERT_TRUE(firstIdx.has_value());
	ASSERT_TRUE(secondIdx.has_value());

	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage);

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientHashIds clientIndices;
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;

	std::optional<uint32_t> lastReadBindingVersion;
	updater(clientHashes, encryptionKeys, clientIndices, numAddedClients, clientsToRemove, lastReadBindingVersion);
	EXPECT_EQ(numAddedClients, size_t{ 2 });
	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 2 });
	ASSERT_TRUE(clientsToRemove.empty());

	ASSERT_TRUE(storage->removeConfirmedClientBinding(*firstIdx));

	updater(clientHashes, encryptionKeys, clientIndices, numAddedClients, clientsToRemove, lastReadBindingVersion);
	EXPECT_EQ(numAddedClients, size_t{ 0 });
	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 2 });
	ASSERT_EQ(clientsToRemove.size(), size_t{ 1 });
	EXPECT_EQ(clientsToRemove[0], size_t{ 0 });
}

TEST_F(NsdClientHashesTest, Updater_SecondCallWithMatchingVersion_SkipsScanAndUpdatesCache)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ServerConfigStorage::ClientBinding binding = makeBinding();
	binding.clientName = "c1";
	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage->addConfirmedClientBinding(std::move(binding));
	ASSERT_TRUE(firstIdx.has_value());

	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage);

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientHashIds clientIndices;
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;

	std::optional<uint32_t> lastReadBindingVersion;
	updater(clientHashes, encryptionKeys, clientIndices, numAddedClients, clientsToRemove, lastReadBindingVersion);
	EXPECT_EQ(numAddedClients, size_t{ 1 });
	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *firstIdx);
	EXPECT_TRUE(clientsToRemove.empty());

	ASSERT_TRUE(lastReadBindingVersion.has_value());

	const std::optional<uint32_t> lastKnownVersion = lastReadBindingVersion;
	numAddedClients = 0;
	clientsToRemove.clear();

	updater(clientHashes, encryptionKeys, clientIndices, numAddedClients, clientsToRemove, lastReadBindingVersion);
	EXPECT_EQ(numAddedClients, size_t{ 0 });
	EXPECT_TRUE(clientsToRemove.empty());
	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *firstIdx);
	EXPECT_EQ(lastReadBindingVersion, lastKnownVersion);
}

TEST_F(NsdClientHashesTest, Init_ClientWithConsumedTags_SkipsAlreadyConsumedTags)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	constexpr size_t TagsPerPeriod = 16;
	constexpr int32_t CurrentPeriod = 700;

	ServerConfigStorage::ClientBinding binding = makeBinding();
	const Cryptography::HashResult nsdHash = binding.nsdIdentificationHash.clone();
	const Cryptography::CipherKey encryptionKey = binding.nsdEncryptionKey.clone();
	const std::optional<ServerConfigStorage::ConnectionIdx> clientIdx = storage->addConfirmedClientBinding(std::move(binding));
	ASSERT_TRUE(clientIdx.has_value());

	// creates the period record that is later updated by consuming tags
	ASSERT_TRUE(storage->getFirstIdentificationKeyIndexesInPeriods(*clientIdx, ServerConfigStorage::IdentificationTagType::Nsd, CurrentPeriod).has_value());
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, ServerConfigStorage::IdentificationTagType::Nsd, CurrentPeriod - 1, 2);
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, ServerConfigStorage::IdentificationTagType::Nsd, CurrentPeriod, 7);
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, ServerConfigStorage::IdentificationTagType::Nsd, CurrentPeriod + 1, 10);

	std::optional<uint32_t> lastReadBindingVersion;
	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientHashIds clientIndices;
	Cryptography::IdentificationTagMap tagMap{ TagsPerPeriod };
	const HiddenNsdServer::InitHashesAndTagsFn initHashesAndTags = ServerShared::makeNsdClientHashesInit(*storage);
	initHashesAndTags(CurrentPeriod, clientHashes, encryptionKeys, clientIndices, tagMap, lastReadBindingVersion);

	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 1 });
	ASSERT_EQ(clientIndices.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *clientIdx);
	EXPECT_EQ(clientHashes[0], nsdHash);
	EXPECT_EQ(encryptionKeys[0], encryptionKey);

	// values are "first unconsumed index" for the previous, current and next periods respectively
	const std::array<uint32_t, 3> firstUnconsumedIndexes = { 3, 8, 11 };
	for (uint32_t periodOffset = 0; periodOffset < firstUnconsumedIndexes.size(); ++periodOffset)
	{
		const uint32_t periodIndex = static_cast<uint32_t>(CurrentPeriod - 1) + periodOffset;
		const uint32_t firstUnconsumedIndex = firstUnconsumedIndexes[periodOffset];
		for (uint32_t indexInPeriod = 0; indexInPeriod < TagsPerPeriod; ++indexInPeriod)
		{
			const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tagMap.consumeTag(
				Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHashes[0], periodIndex, indexInPeriod)
			);

			EXPECT_EQ(indexInPeriod >= firstUnconsumedIndex, payload.has_value()) << "period " << periodIndex << ", index " << indexInPeriod;
			if (payload.has_value())
			{
				EXPECT_EQ(payload->clientIndex, 0u);
				EXPECT_EQ(payload->periodIndex, periodIndex);
				EXPECT_EQ(payload->keyIndexInPeriod, indexInPeriod);
			}
		}
	}
}
