// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <filesystem>

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/cryptography/utils/random.h"

#include "server_shared/encrypted_request_identification_tags.h"
#include "server_shared/server_storage.h"

class EncryptedRequestIdentificationTagsTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_encrypted_request_identification_tags";
	static constexpr size_t TagsPerPeriod = 256;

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

	static std::optional<ServerConfigStorage::ConnectionIdx> addClient(ServerConfigStorage& storage)
	{
		return storage.addConfirmedClientBinding(makeBinding());
	}

	static uint64_t makeTag(const Cryptography::HashResult& hash, const int32_t period, const uint32_t keyIndexInPeriod)
	{
		return Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(hash, static_cast<uint32_t>(period), keyIndexInPeriod);
	}
};

TEST_F(EncryptedRequestIdentificationTagsTest, ResetFromStorage_WithConfirmedClients_PopulatesHashesAndTags)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = addClient(*storage);
	const std::optional<ServerConfigStorage::ConnectionIdx> secondIdx = addClient(*storage);
	ASSERT_TRUE(firstIdx.has_value());
	ASSERT_TRUE(secondIdx.has_value());

	constexpr int32_t currentPeriod = 1000;
	ServerShared::EncryptedRequestIdentificationTags tags(*storage, TagsPerPeriod, [] {
		return currentPeriod;
	});
	tags.resetFromStorage();

	ASSERT_EQ(tags.clientHashes().size(), size_t{ 2 });
	ASSERT_EQ(tags.clientIndices().size(), size_t{ 2 });
	EXPECT_EQ(tags.clientIndices()[0], *firstIdx);
	EXPECT_EQ(tags.clientIndices()[1], *secondIdx);
	EXPECT_EQ(tags.currentTagPeriod(), currentPeriod);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tags.tagMap().consumeTag(makeTag(tags.clientHashes()[0], currentPeriod, 0));
	ASSERT_TRUE(payload.has_value());
	EXPECT_EQ(payload->clientIndex, 0u);
	EXPECT_EQ(payload->periodIndex, static_cast<uint32_t>(currentPeriod));
	EXPECT_EQ(payload->keyIndexInPeriod, 0u);
}

TEST_F(EncryptedRequestIdentificationTagsTest, Update_ClientAddedAfterReset_PopulatesTagsForNewClient)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(addClient(*storage).has_value());

	constexpr int32_t currentPeriod = 1000;
	ServerShared::EncryptedRequestIdentificationTags tags(*storage, TagsPerPeriod, [] {
		return currentPeriod;
	});
	tags.resetFromStorage();
	ASSERT_EQ(tags.clientHashes().size(), size_t{ 1 });

	const std::optional<ServerConfigStorage::ConnectionIdx> newIdx = addClient(*storage);
	ASSERT_TRUE(newIdx.has_value());

	tags.update();

	ASSERT_EQ(tags.clientHashes().size(), size_t{ 2 });
	ASSERT_EQ(tags.clientIndices().size(), size_t{ 2 });
	EXPECT_EQ(tags.clientIndices()[1], *newIdx);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tags.tagMap().consumeTag(makeTag(tags.clientHashes()[1], currentPeriod, 0));
	ASSERT_TRUE(payload.has_value());
	EXPECT_EQ(payload->clientIndex, 1u);
	EXPECT_EQ(payload->periodIndex, static_cast<uint32_t>(currentPeriod));
}

TEST_F(EncryptedRequestIdentificationTagsTest, Update_ClientRemoved_TagsRemovedImmediatelyAndAppliedAfterPeriodAdvance)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = addClient(*storage);
	const std::optional<ServerConfigStorage::ConnectionIdx> removedIdx = addClient(*storage);
	const std::optional<ServerConfigStorage::ConnectionIdx> thirdIdx = addClient(*storage);
	ASSERT_TRUE(firstIdx.has_value());
	ASSERT_TRUE(removedIdx.has_value());
	ASSERT_TRUE(thirdIdx.has_value());

	int32_t currentPeriod = 1000;
	ServerShared::EncryptedRequestIdentificationTags tags(*storage, TagsPerPeriod, [&currentPeriod] {
		return currentPeriod;
	});
	tags.resetFromStorage();
	ASSERT_EQ(tags.clientHashes().size(), size_t{ 3 });

	const Cryptography::HashResult firstHash = tags.clientHashes()[0].clone();
	const Cryptography::HashResult removedHash = tags.clientHashes()[1].clone();
	const Cryptography::HashResult thirdHash = tags.clientHashes()[2].clone();

	ASSERT_TRUE(storage->removeConfirmedClientBinding(*removedIdx));

	tags.update();
	ASSERT_EQ(tags.clientHashes().size(), size_t{ 3 });
	EXPECT_FALSE(tags.tagMap().consumeTag(makeTag(removedHash, currentPeriod, 0)).has_value());

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> thirdBeforeAdvance = tags.tagMap().consumeTag(makeTag(thirdHash, currentPeriod, 0));
	ASSERT_TRUE(thirdBeforeAdvance.has_value());
	EXPECT_EQ(thirdBeforeAdvance->clientIndex, 2u);

	++currentPeriod;
	tags.update();

	EXPECT_EQ(tags.currentTagPeriod(), currentPeriod);
	ASSERT_EQ(tags.clientHashes().size(), size_t{ 2 });
	ASSERT_EQ(tags.clientIndices().size(), size_t{ 2 });
	EXPECT_EQ(tags.clientIndices()[0], *firstIdx);
	EXPECT_EQ(tags.clientIndices()[1], *thirdIdx);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> thirdAfterAdvance = tags.tagMap().consumeTag(makeTag(thirdHash, 1000, 1));
	ASSERT_TRUE(thirdAfterAdvance.has_value());
	EXPECT_EQ(thirdAfterAdvance->clientIndex, 1u);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> thirdNextPeriod = tags.tagMap().consumeTag(makeTag(thirdHash, currentPeriod + 1, 0));
	ASSERT_TRUE(thirdNextPeriod.has_value());
	EXPECT_EQ(thirdNextPeriod->clientIndex, 1u);

	EXPECT_FALSE(tags.tagMap().consumeTag(makeTag(firstHash, 999, 0)).has_value());
	EXPECT_FALSE(tags.tagMap().consumeTag(makeTag(removedHash, currentPeriod + 1, 0)).has_value());
	EXPECT_FALSE(tags.tagMap().consumeTag(makeTag(removedHash, 1000, 1)).has_value());
}

TEST_F(EncryptedRequestIdentificationTagsTest, Update_RepeatedCallsWithNoBindingChange_KeepStateAndPickUpLaterAdd)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(addClient(*storage).has_value());

	constexpr int32_t currentPeriod = 1000;
	ServerShared::EncryptedRequestIdentificationTags tags(*storage, TagsPerPeriod, [] {
		return currentPeriod;
	});
	tags.resetFromStorage();
	ASSERT_EQ(tags.clientHashes().size(), size_t{ 1 });
	ASSERT_EQ(tags.clientIndices().size(), size_t{ 1 });

	// repeated updates without any binding changes keep the state intact
	tags.update();
	tags.update();

	ASSERT_EQ(tags.clientHashes().size(), size_t{ 1 });
	ASSERT_EQ(tags.clientIndices().size(), size_t{ 1 });

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tags.tagMap().consumeTag(makeTag(tags.clientHashes()[0], currentPeriod, 0));
	ASSERT_TRUE(payload.has_value());
	EXPECT_EQ(payload->clientIndex, 0u);
	EXPECT_EQ(payload->periodIndex, static_cast<uint32_t>(currentPeriod));

	const std::optional<ServerConfigStorage::ConnectionIdx> newIdx = addClient(*storage);
	ASSERT_TRUE(newIdx.has_value());

	tags.update();

	ASSERT_EQ(tags.clientHashes().size(), size_t{ 2 });
	ASSERT_EQ(tags.clientIndices().size(), size_t{ 2 });
	EXPECT_EQ(tags.clientIndices()[1], *newIdx);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> newPayload = tags.tagMap().consumeTag(makeTag(tags.clientHashes()[1], currentPeriod, 0));
	ASSERT_TRUE(newPayload.has_value());
	EXPECT_EQ(newPayload->clientIndex, 1u);
	EXPECT_EQ(newPayload->periodIndex, static_cast<uint32_t>(currentPeriod));
}

TEST_F(EncryptedRequestIdentificationTagsTest, Update_RepeatedCallBeforePeriodAdvance_PreservesPendingRemovals)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = addClient(*storage);
	const std::optional<ServerConfigStorage::ConnectionIdx> removedIdx = addClient(*storage);
	ASSERT_TRUE(firstIdx.has_value());
	ASSERT_TRUE(removedIdx.has_value());

	int32_t currentPeriod = 1000;
	ServerShared::EncryptedRequestIdentificationTags tags(*storage, TagsPerPeriod, [&currentPeriod] {
		return currentPeriod;
	});
	tags.resetFromStorage();
	ASSERT_EQ(tags.clientHashes().size(), size_t{ 2 });

	const Cryptography::HashResult removedHash = tags.clientHashes()[1].clone();

	ASSERT_TRUE(storage->removeConfirmedClientBinding(*removedIdx));

	tags.update();
	tags.update();

	++currentPeriod;
	tags.update();

	EXPECT_EQ(tags.currentTagPeriod(), 1001);
	ASSERT_EQ(tags.clientHashes().size(), size_t{ 1 });
	ASSERT_EQ(tags.clientIndices().size(), size_t{ 1 });
	EXPECT_EQ(tags.clientIndices()[0], *firstIdx);

	EXPECT_FALSE(tags.tagMap().consumeTag(makeTag(removedHash, 1001, 0)).has_value());
}

TEST_F(EncryptedRequestIdentificationTagsTest, Update_ClockMovesBackwards_KeepsLastPeriod)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(addClient(*storage).has_value());

	int32_t currentPeriod = 1000;
	ServerShared::EncryptedRequestIdentificationTags tags(*storage, TagsPerPeriod, [&currentPeriod] {
		return currentPeriod;
	});
	tags.resetFromStorage();
	ASSERT_EQ(tags.currentTagPeriod(), 1000);

	currentPeriod = 999;
	tags.update();

	EXPECT_EQ(tags.currentTagPeriod(), 1000);
}

TEST_F(EncryptedRequestIdentificationTagsTest, ResetFromStorage_ClientWithConsumedTags_SkipsAlreadyConsumedTags)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	constexpr int32_t currentPeriod = 1000;
	const std::optional<ServerConfigStorage::ConnectionIdx> clientIdx = addClient(*storage);
	ASSERT_TRUE(clientIdx.has_value());

	// creates the period record that is later updated by consuming tags
	ASSERT_TRUE(storage->getFirstIdentificationKeyIndexesInPeriods(*clientIdx, ServerConfigStorage::IdentificationTagType::EncryptedRequest, currentPeriod).has_value());
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, ServerConfigStorage::IdentificationTagType::EncryptedRequest, currentPeriod - 1, 4);
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, ServerConfigStorage::IdentificationTagType::EncryptedRequest, currentPeriod, 130);
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, ServerConfigStorage::IdentificationTagType::EncryptedRequest, currentPeriod + 1, TagsPerPeriod - 1);

	ServerShared::EncryptedRequestIdentificationTags tags(*storage, TagsPerPeriod, [] {
		return currentPeriod;
	});
	tags.resetFromStorage();

	ASSERT_EQ(tags.clientHashes().size(), size_t{ 1 });

	// values are "first unconsumed index" for the previous, current and next periods respectively
	const std::array<uint32_t, 3> firstUnconsumedIndexes = { 5, 131, TagsPerPeriod };
	for (uint32_t periodOffset = 0; periodOffset < firstUnconsumedIndexes.size(); ++periodOffset)
	{
		const int32_t periodIndex = currentPeriod - 1 + static_cast<int32_t>(periodOffset);
		const uint32_t firstUnconsumedIndex = firstUnconsumedIndexes[periodOffset];
		for (uint32_t indexInPeriod = 0; indexInPeriod < TagsPerPeriod; ++indexInPeriod)
		{
			const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tags.tagMap().consumeTag(makeTag(tags.clientHashes()[0], periodIndex, indexInPeriod));

			EXPECT_EQ(indexInPeriod >= firstUnconsumedIndex, payload.has_value()) << "period " << periodIndex << ", index " << indexInPeriod;
			if (payload.has_value())
			{
				EXPECT_EQ(payload->clientIndex, 0u);
				EXPECT_EQ(payload->periodIndex, static_cast<uint32_t>(periodIndex));
				EXPECT_EQ(payload->keyIndexInPeriod, indexInPeriod);
			}
		}
	}
}
