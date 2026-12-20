// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/random.h"

#include "client_shared/client_storage.h"

class ClientConfigStorageTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_client_config_storage";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	static ClientConfigStorage::ServerBinding makeRandomBinding(std::string serverName)
	{
		ClientConfigStorage::ServerBinding binding;
		binding.serverName = std::move(serverName);
		Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.nsdEncryptionKey);
		Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		return binding;
	}
};

TEST_F(ClientConfigStorageTest, Storage_Created_NoErrors)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	EXPECT_TRUE(storage.has_value());
}

TEST_F(ClientConfigStorageTest, EmptyStorage_GetNonExistentConfirmedServer_ReturnsNone)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);
	EXPECT_FALSE(storage->hasConfirmedServerBinding(id));
	EXPECT_FALSE(storage->getConfirmedServerBinding(id).has_value());
}

TEST_F(ClientConfigStorageTest, Storage_AddConfirmedServerAndGetIt_ReturnsTheBinding)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);

	ClientConfigStorage::ServerBinding binding;
	binding.serverName = "asdf";
	Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
	Cryptography::fillWithRandomBytes(binding.nsdEncryptionKey);
	Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
	Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
	fillHybridKeypairWithRandomBytes(binding.staticKeys);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id, binding));

	EXPECT_TRUE(storage->hasConfirmedServerBinding(id));

	std::optional<ClientConfigStorage::ServerBinding> result = storage->getConfirmedServerBinding(id);
	ASSERT_TRUE(result.has_value());

	EXPECT_EQ(result->serverIdx, uint8_t(0));
	EXPECT_EQ(result->serverName, binding.serverName);
	EXPECT_EQ(result->nsdIdentificationHash, binding.nsdIdentificationHash);
	EXPECT_EQ(result->nsdEncryptionKey, binding.nsdEncryptionKey);
	EXPECT_EQ(result->encryptedRequestIdentificationHash, binding.encryptedRequestIdentificationHash);
	EXPECT_EQ(result->remoteStaticKey, binding.remoteStaticKey);
	EXPECT_EQ(result->staticKeys.publicKey(), binding.staticKeys.publicKey());
	EXPECT_EQ(result->staticKeys.secretKey(), binding.staticKeys.secretKey());
}

TEST_F(ClientConfigStorageTest, Storage_RemoveExistingConfirmedBindingAndGetIt_ReturnsNone)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);

	ClientConfigStorage::ServerBinding binding;
	binding.serverName = "asdf";
	Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
	Cryptography::fillWithRandomBytes(binding.nsdEncryptionKey);
	Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
	Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
	fillHybridKeypairWithRandomBytes(binding.staticKeys);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id, binding));

	EXPECT_TRUE(storage->removeConfirmedServerBinding(id));

	EXPECT_FALSE(storage->hasConfirmedServerBinding(id));
	EXPECT_FALSE(storage->getConfirmedServerBinding(id).has_value());
	EXPECT_FALSE(storage->removeConfirmedServerBinding(id));
}

TEST_F(ClientConfigStorageTest, EmptyStorage_TryToRemoveConfirmedServer_ReturnsFalse)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);
	EXPECT_FALSE(storage->removeConfirmedServerBinding(id));
}

TEST_F(ClientConfigStorageTest, EmptyStorage_GetAllConfirmedServers_ReturnsEmpty)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_TRUE(storage->getAllConfirmedServers().empty());
}

TEST_F(ClientConfigStorageTest, Storage_AddTwoServers_GetAllReturnsBoth)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id1{};
	ClientConfigStorage::ServerId id2{};
	Cryptography::fillWithRandomBytes(id1);
	Cryptography::fillWithRandomBytes(id2);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id1, makeRandomBinding("server one")));
	ASSERT_TRUE(storage->addConfirmedServerBinding(id2, makeRandomBinding("server two")));

	const std::vector<ClientConfigStorage::ConfirmedServerListItem> servers = storage->getAllConfirmedServers();
	ASSERT_EQ(servers.size(), size_t{ 2 });

	const auto findById = [&servers](const ClientConfigStorage::ServerId& id) {
		return std::find_if(servers.begin(), servers.end(), [&id](const ClientConfigStorage::ConfirmedServerListItem& item) {
			return item.serverId == id;
		});
	};

	const auto server1 = findById(id1);
	ASSERT_NE(server1, servers.end());
	EXPECT_EQ(server1->serverName, "server one");

	const auto server2 = findById(id2);
	ASSERT_NE(server2, servers.end());
	EXPECT_EQ(server2->serverName, "server two");
}

TEST_F(ClientConfigStorageTest, Storage_AddTwoServers_AssignsDifferentServerIndexes)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id1{};
	ClientConfigStorage::ServerId id2{};
	Cryptography::fillWithRandomBytes(id1);
	Cryptography::fillWithRandomBytes(id2);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id1, makeRandomBinding("server one")));
	ASSERT_TRUE(storage->addConfirmedServerBinding(id2, makeRandomBinding("server two")));

	const std::optional<ClientConfigStorage::ServerBinding> binding1 = storage->getConfirmedServerBinding(id1);
	const std::optional<ClientConfigStorage::ServerBinding> binding2 = storage->getConfirmedServerBinding(id2);
	ASSERT_TRUE(binding1.has_value());
	ASSERT_TRUE(binding2.has_value());
	EXPECT_NE(binding1->serverIdx, binding2->serverIdx);
}

TEST_F(ClientConfigStorageTest, Storage_AddServer_GetAllIdentificationHashes_ReturnsHashesForBothTypes)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);

	const ClientConfigStorage::ServerBinding binding = makeRandomBinding("server");
	ASSERT_TRUE(storage->addConfirmedServerBinding(id, binding));

	const std::optional<ClientConfigStorage::ServerBinding> storedBinding = storage->getConfirmedServerBinding(id);
	ASSERT_TRUE(storedBinding.has_value());

	{
		std::vector<ClientConfigStorage::ServerIdentificationHashData> hashes;
		storage->getAllIdentificationHashes(ClientConfigStorage::IdentificationTagType::Nsd, hashes);

		ASSERT_EQ(hashes.size(), size_t{ 1 });
		EXPECT_EQ(hashes[0].serverIdx, storedBinding->serverIdx);
		EXPECT_EQ(hashes[0].hash, binding.nsdIdentificationHash);
		ASSERT_TRUE(hashes[0].encryptionKey.has_value());
		EXPECT_EQ(*hashes[0].encryptionKey, binding.nsdEncryptionKey);
	}

	{
		std::vector<ClientConfigStorage::ServerIdentificationHashData> hashes;
		storage->getAllIdentificationHashes(ClientConfigStorage::IdentificationTagType::EncryptedRequest, hashes);

		ASSERT_EQ(hashes.size(), size_t{ 1 });
		EXPECT_EQ(hashes[0].serverIdx, storedBinding->serverIdx);
		EXPECT_EQ(hashes[0].hash, binding.encryptedRequestIdentificationHash);
		EXPECT_FALSE(hashes[0].encryptionKey.has_value());
	}
}

TEST_F(ClientConfigStorageTest, EmptyStorage_GetConfirmedServersAsBitmask_ReturnsZero)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_EQ(storage->getConfirmedServersAsBitmask(), uint64_t(0));
}

TEST_F(ClientConfigStorageTest, StorageWithTwoServers_GetConfirmedServersAsBitmask_ReturnsBothServerBits)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id1{};
	ClientConfigStorage::ServerId id2{};
	Cryptography::fillWithRandomBytes(id1);
	Cryptography::fillWithRandomBytes(id2);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id1, makeRandomBinding("server one")));
	ASSERT_TRUE(storage->addConfirmedServerBinding(id2, makeRandomBinding("server two")));

	const std::optional<ClientConfigStorage::ServerBinding> binding1 = storage->getConfirmedServerBinding(id1);
	const std::optional<ClientConfigStorage::ServerBinding> binding2 = storage->getConfirmedServerBinding(id2);
	ASSERT_TRUE(binding1.has_value());
	ASSERT_TRUE(binding2.has_value());

	const uint64_t expected = (uint64_t(1) << binding1->serverIdx) | (uint64_t(1) << binding2->serverIdx);
	EXPECT_EQ(storage->getConfirmedServersAsBitmask(), expected);
}

TEST_F(ClientConfigStorageTest, Storage_RemoveServerAndGetConfirmedServersAsBitmask_ExcludesRemovedServer)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id1{};
	ClientConfigStorage::ServerId id2{};
	Cryptography::fillWithRandomBytes(id1);
	Cryptography::fillWithRandomBytes(id2);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id1, makeRandomBinding("server one")));
	ASSERT_TRUE(storage->addConfirmedServerBinding(id2, makeRandomBinding("server two")));

	const std::optional<ClientConfigStorage::ServerBinding> binding2 = storage->getConfirmedServerBinding(id2);
	ASSERT_TRUE(binding2.has_value());

	ASSERT_TRUE(storage->removeConfirmedServerBinding(id1));

	EXPECT_EQ(storage->getConfirmedServersAsBitmask(), uint64_t(1) << binding2->serverIdx);
}
