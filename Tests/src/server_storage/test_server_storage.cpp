// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "tests/helper_utils.h"
#include "tests/random_helpers.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/random.h"
#include "common_shared/serialization/number_serialization.h"
#include "common_shared/storage/lmdb_environment.h"
#include "common_shared/storage/lmdb_helpers.h"

#include "server_shared/server_storage.h"
#include "server_shared/server_storage_versioning.h"

class ServerStorageTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_server_storage";
	static constexpr std::zstring_view CLIENT_BINDING_VERSION_DB_NAME = "clientBindingVersion";
	static constexpr std::array<std::byte, 1> CLIENT_BINDING_VERSION_KEY = { std::byte(0x00) };
	static constexpr std::zstring_view CONFIRMED_DB_NAME = "confirmed";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	std::optional<std::array<uint32_t, 3>> tagIndexes(uint32_t previous, uint32_t current, uint32_t next)
	{
		return std::optional<std::array<uint32_t, 3>>{ { previous, current, next } };
	}

	static ServerConfigStorage::ClientBinding makeRandomBinding(std::string clientName)
	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = std::move(clientName);
		Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.nsdEncryptionKey);
		Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		return binding;
	}

	static std::optional<uint32_t> readClientBindingVersion()
	{
		const std::filesystem::path dbPath = std::filesystem::path(TEST_DATA_PATH) / "server_config_storage";
		Lmdb::Result<Lmdb::ReadOnlyEnvironment> envResult = Lmdb::ReadOnlyEnvironment::open(dbPath, 5, 0);
		if (envResult.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the read-only environment to read the client binding version";
			return std::nullopt;
		}

		Lmdb::ReadOnlyEnvironment environment = envResult.consumeResult();

		Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(environment, CLIENT_BINDING_VERSION_DB_NAME);
		if (wrapper.isError()) [[unlikely]]
		{
			// the version DB is created lazily, so it does not exist until the first binding change
			return std::nullopt;
		}

		std::array<std::byte, sizeof(uint32_t)> value;
		size_t readBytes = 0;
		const Lmdb::ReturnCode returnCode = wrapper->database.get(CLIENT_BINDING_VERSION_KEY, value, readBytes);
		if (returnCode == Lmdb::ReturnCode::NotFound)
		{
			return std::nullopt;
		}
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not read the client binding version";
			return std::nullopt;
		}
		if (readBytes != value.size()) [[unlikely]]
		{
			ADD_FAILURE() << "Unexpected client binding version value size: " << readBytes;
			return std::nullopt;
		}
		return Serialization::readUint32(value);
	}

	static void dropClientBindingVersionDb()
	{
		const std::filesystem::path dbPath = std::filesystem::path(TEST_DATA_PATH) / "server_config_storage";
		Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = Lmdb::ReadWriteEnvironment::open(dbPath, 5, ServerStorageVersioning::createServerConfigStorageUpdater());
		if (envResult.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the environment to drop the client binding version database";
			return;
		}

		Lmdb::ReadWriteEnvironment environment = envResult.consumeResult();

		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, CLIENT_BINDING_VERSION_DB_NAME);
		if (wrapper.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the client binding version database";
			return;
		}

		if (wrapper->database.dropDatabase() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not drop the client binding version database";
		}
		if (wrapper->commitTransactionNoCursors() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not commit the transaction dropping the client binding version database";
		}
	}

	static void setClientBindingVersion(uint32_t value)
	{
		const std::filesystem::path dbPath = std::filesystem::path(TEST_DATA_PATH) / "server_config_storage";
		Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = Lmdb::ReadWriteEnvironment::open(dbPath, 5, ServerStorageVersioning::createServerConfigStorageUpdater());
		if (envResult.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the environment to set the client binding version";
			return;
		}

		Lmdb::ReadWriteEnvironment environment = envResult.consumeResult();

		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, CLIENT_BINDING_VERSION_DB_NAME);
		if (wrapper.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the client binding version database";
			return;
		}

		std::array<std::byte, sizeof(uint32_t)> versionValue;
		Serialization::writeUint32(versionValue, value);
		if (wrapper->database.put(CLIENT_BINDING_VERSION_KEY, versionValue) != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not write the client binding version";
			return;
		}
		if (wrapper->commitTransactionNoCursors() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not commit the transaction with the new client binding version";
		}
	}

	static void dropConfirmedDb()
	{
		const std::filesystem::path dbPath = std::filesystem::path(TEST_DATA_PATH) / "server_config_storage";
		Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = Lmdb::ReadWriteEnvironment::open(dbPath, 5, ServerStorageVersioning::createServerConfigStorageUpdater());
		if (envResult.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the environment to drop the confirmed database";
			return;
		}

		Lmdb::ReadWriteEnvironment environment = envResult.consumeResult();

		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, CONFIRMED_DB_NAME);
		if (wrapper.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the confirmed database";
			return;
		}

		if (wrapper->database.dropDatabase() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not drop the confirmed database";
		}
		if (wrapper->commitTransactionNoCursors() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not commit the transaction dropping the confirmed database";
		}
	}
};

TEST_F(ServerStorageTest, Storage_Created_NoErrors)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	EXPECT_TRUE(configStorage.has_value());
}

TEST_F(ServerStorageTest, EmptyStorage_GetNonExistentConfirmedServer_ReturnsNone)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	ServerConfigStorage::ConnectionIdx idx = getRandom<ServerConfigStorage::ConnectionIdx>(getSessionRandomSeed());
	EXPECT_FALSE(configStorage->hasConfirmedClientBinding(idx));
	EXPECT_FALSE(configStorage->getConfirmedClientBinding(idx).has_value());
}

TEST_F(ServerStorageTest, Storage_AddConfirmedServerAndGetIt_ReturnsTheBinding)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	Cryptography::HashResult nsdIdentificationHash{};
	Cryptography::fillWithRandomBytes(nsdIdentificationHash);
	Cryptography::CipherKey nsdEncryptionKey{};
	Cryptography::fillWithRandomBytes(nsdEncryptionKey);
	Cryptography::HashResult encryptedRequestIdentificationHash{};
	Cryptography::fillWithRandomBytes(encryptedRequestIdentificationHash);

	std::string clientName = "asdf";
	Cryptography::HybridPublicKey remoteStaticKey;
	Cryptography::HybridKeypair staticKeys;
	Cryptography::fillWithRandomBytes(remoteStaticKey);
	fillHybridKeypairWithRandomBytes(staticKeys);
	ServerConfigStorage::ClientBinding binding{
		.clientName = clientName,
		.nsdIdentificationHash = nsdIdentificationHash.clone(),
		.nsdEncryptionKey = nsdEncryptionKey.clone(),
		.encryptedRequestIdentificationHash = encryptedRequestIdentificationHash.clone(),
		.remoteStaticKey = remoteStaticKey.clone(),
		.staticKeys = staticKeys.clone(),
	};

	const auto idx = configStorage->addConfirmedClientBinding(std::move(binding));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->hasConfirmedClientBinding(*idx));

	std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());

	EXPECT_EQ(result->clientName, clientName);
	EXPECT_EQ(result->nsdIdentificationHash, nsdIdentificationHash);
	EXPECT_EQ(result->nsdEncryptionKey, nsdEncryptionKey);
	EXPECT_EQ(result->encryptedRequestIdentificationHash, encryptedRequestIdentificationHash);
	EXPECT_EQ(result->remoteStaticKey, remoteStaticKey);
	EXPECT_EQ(result->staticKeys.publicKey(), staticKeys.publicKey());
	EXPECT_EQ(result->staticKeys.secretKey(), staticKeys.secretKey());
}

TEST_F(ServerStorageTest, Storage_AddConfirmedServerWithNameConflictAndGetIt_ReturnsServerWithUniqueName)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	for (size_t i = 0; i < 5; ++i)
	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "asdf";
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		configStorage->addConfirmedClientBinding(std::move(binding));
	}

	Cryptography::HashResult nsdIdentificationHash{};
	Cryptography::fillWithRandomBytes(nsdIdentificationHash);
	Cryptography::CipherKey nsdEncryptionKey{};
	Cryptography::fillWithRandomBytes(nsdEncryptionKey);
	Cryptography::HashResult encryptedRequestIdentificationHash{};
	Cryptography::fillWithRandomBytes(encryptedRequestIdentificationHash);
	std::string clientName = "asdf";
	Cryptography::HybridPublicKey remoteStaticKey;
	Cryptography::HybridKeypair staticKeys;
	Cryptography::fillWithRandomBytes(remoteStaticKey);
	fillHybridKeypairWithRandomBytes(staticKeys);
	ServerConfigStorage::ClientBinding binding{
		.clientName = clientName,
		.nsdIdentificationHash = nsdIdentificationHash.clone(),
		.nsdEncryptionKey = nsdEncryptionKey.clone(),
		.encryptedRequestIdentificationHash = encryptedRequestIdentificationHash.clone(),
		.remoteStaticKey = remoteStaticKey.clone(),
		.staticKeys = staticKeys.clone(),
	};
	const auto idx = configStorage->addConfirmedClientBinding(std::move(binding));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->hasConfirmedClientBinding(*idx));

	std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());

	EXPECT_EQ(result->clientName, "asdf_5");
	EXPECT_EQ(result->nsdIdentificationHash, nsdIdentificationHash);
	EXPECT_EQ(result->nsdEncryptionKey, nsdEncryptionKey);
	EXPECT_EQ(result->encryptedRequestIdentificationHash, encryptedRequestIdentificationHash);
	EXPECT_EQ(result->remoteStaticKey, remoteStaticKey);
	EXPECT_EQ(result->staticKeys.publicKey(), staticKeys.publicKey());
	EXPECT_EQ(result->staticKeys.secretKey(), staticKeys.secretKey());
}

TEST_F(ServerStorageTest, Storage_AddConfirmedServerWithComplexNameConflictAndGetIt_ReturnsServerWithUniqueName)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "asdf";
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		configStorage->addConfirmedClientBinding(std::move(binding));
	}

	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "asdf_1";
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		configStorage->addConfirmedClientBinding(std::move(binding));
	}

	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "asdf_1000";
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		configStorage->addConfirmedClientBinding(std::move(binding));
	}

	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "asdf2";
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		configStorage->addConfirmedClientBinding(std::move(binding));
	}

	{
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = "asdf_3";
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		configStorage->addConfirmedClientBinding(std::move(binding));
	}

	Cryptography::HashResult nsdIdentificationHash{};
	Cryptography::fillWithRandomBytes(nsdIdentificationHash);
	Cryptography::CipherKey nsdEncryptionKey{};
	Cryptography::fillWithRandomBytes(nsdEncryptionKey);
	Cryptography::HashResult encryptedRequestIdentificationHash{};
	Cryptography::fillWithRandomBytes(encryptedRequestIdentificationHash);
	std::string clientName = "asdf";
	Cryptography::HybridPublicKey remoteStaticKey;
	Cryptography::HybridKeypair staticKeys;
	Cryptography::fillWithRandomBytes(remoteStaticKey);
	fillHybridKeypairWithRandomBytes(staticKeys);
	ServerConfigStorage::ClientBinding binding{
		.clientName = clientName,
		.nsdIdentificationHash = nsdIdentificationHash.clone(),
		.nsdEncryptionKey = nsdEncryptionKey.clone(),
		.encryptedRequestIdentificationHash = encryptedRequestIdentificationHash.clone(),
		.remoteStaticKey = remoteStaticKey.clone(),
		.staticKeys = staticKeys.clone(),
	};
	const auto idx = configStorage->addConfirmedClientBinding(std::move(binding));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->hasConfirmedClientBinding(*idx));

	std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());

	EXPECT_EQ(result->clientName, "asdf_2");
	EXPECT_EQ(result->nsdIdentificationHash, nsdIdentificationHash);
	EXPECT_EQ(result->nsdEncryptionKey, nsdEncryptionKey);
	EXPECT_EQ(result->encryptedRequestIdentificationHash, encryptedRequestIdentificationHash);
	EXPECT_EQ(result->remoteStaticKey, remoteStaticKey);
	EXPECT_EQ(result->staticKeys.publicKey(), staticKeys.publicKey());
	EXPECT_EQ(result->staticKeys.secretKey(), staticKeys.secretKey());
}

TEST_F(ServerStorageTest, Storage_RemoveExistingConfirmedBindingAndGetIt_ReturnsNone)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	ServerConfigStorage::ClientBinding binding;
	binding.clientName = "asdf";
	Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
	fillHybridKeypairWithRandomBytes(binding.staticKeys);

	const auto idx = configStorage->addConfirmedClientBinding(std::move(binding));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->removeConfirmedClientBinding(*idx));

	EXPECT_FALSE(configStorage->hasConfirmedClientBinding(*idx));
	EXPECT_FALSE(configStorage->getConfirmedClientBinding(*idx).has_value());
	EXPECT_TRUE(configStorage->removeConfirmedClientBinding(*idx));
}

TEST_F(ServerStorageTest, EmptyStorage_TryToRemoveConfirmedServer_ReturnsFalse)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	ServerConfigStorage::ConnectionIdx idx = getRandom<ServerConfigStorage::ConnectionIdx>(getSessionRandomSeed());
	EXPECT_TRUE(configStorage->removeConfirmedClientBinding(idx));
}

TEST_F(ServerStorageTest, EmptyStorage_GetOrGenerateServerIdTwice_ReturnsTheSameId)
{
	std::optional<std::array<std::byte, 16>> serverId1{};
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		serverId1 = configStorage->getOrGenerateServerId();
		EXPECT_TRUE(serverId1.has_value());
	}

	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		auto serverId2 = configStorage->getOrGenerateServerId();
		EXPECT_TRUE(serverId2.has_value());
		EXPECT_EQ(serverId1, serverId2);
	}
}

TEST_F(ServerStorageTest, Storage_ConsumeIdentificationKey_IncrementsIndexInCurrentPeriod)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 0);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 1, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 5);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 6, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 5);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 6, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 3);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 6, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 2, 0);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 6, 1));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 0, 10);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(11, 6, 1));

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 1, 0);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 2, 3);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 0, 8);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(9, 1, 4));
}

TEST_F(ServerStorageTest, Storage_ConsumeIdentificationKey_DifferentServersOrTagTypesDoNotAffectEachOther)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 0, 3);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 5);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 2, 19421);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(4, 6, 19422));

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 0, 3);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 1, 5);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 2, 19421);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(4, 6, 19422));

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 0, 3);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1, 5);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 2, 19421);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1), tagIndexes(4, 6, 19422));
}

TEST_F(ServerStorageTest, Storage_ConsumeIdentificationKeyAndProgressPeriods_IncrementedPeriodsStayWithinWindow)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 0), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 0, 10);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 20);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 0), tagIndexes(0, 11, 21));
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(11, 21, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 0, 30);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 40);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 2, 50);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 2), tagIndexes(41, 51, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 60);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 2, 70);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 3, 80);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 4), tagIndexes(81, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 3, 90);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 4, 100);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 5, 110);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 3), tagIndexes(0, 91, 101));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 2, 120);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 3, 130);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 4, 140);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 121));
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 0, 150);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 1, 160);
	storage->consumeIdentificationKeyIndexesInPeriod(0, ServerConfigStorage::IdentificationTagType::Nsd, 2, 170);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(0, ServerConfigStorage::IdentificationTagType::Nsd, 0), tagIndexes(0, 151, 161));
}

TEST_F(ServerStorageTest, Storage_RemoveConfirmedBinding_RemovesIdentificationKeys)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 0, 10);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 1, 20);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 2, 30);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 0, 40);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1, 50);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 2, 60);

	EXPECT_TRUE(storage->removeConfirmedClientBinding(10));

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1), tagIndexes(0, 0, 0));
}

TEST_F(ServerStorageTest, Storage_RemoveConfirmedBinding_IdentificationKeysForOtherServersStay)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 0, 10);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 1, 20);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::Nsd, 2, 30);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 0, 40);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1, 50);
	storage->consumeIdentificationKeyIndexesInPeriod(10, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 2, 60);
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(20, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(0, 0, 0));
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(20, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1), tagIndexes(0, 0, 0));
	storage->consumeIdentificationKeyIndexesInPeriod(20, ServerConfigStorage::IdentificationTagType::Nsd, 0, 70);
	storage->consumeIdentificationKeyIndexesInPeriod(20, ServerConfigStorage::IdentificationTagType::Nsd, 1, 80);
	storage->consumeIdentificationKeyIndexesInPeriod(20, ServerConfigStorage::IdentificationTagType::Nsd, 2, 90);
	storage->consumeIdentificationKeyIndexesInPeriod(20, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 0, 110);
	storage->consumeIdentificationKeyIndexesInPeriod(20, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1, 120);
	storage->consumeIdentificationKeyIndexesInPeriod(20, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 2, 130);

	EXPECT_TRUE(storage->removeConfirmedClientBinding(10));

	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(20, ServerConfigStorage::IdentificationTagType::Nsd, 1), tagIndexes(71, 81, 91));
	EXPECT_EQ(storage->getFirstIdentificationKeyIndexesInPeriods(20, ServerConfigStorage::IdentificationTagType::EncryptedRequest, 1), tagIndexes(111, 121, 131));
}

TEST_F(ServerStorageTest, EmptyStorage_GetAllConfirmedClients_ReturnsEmpty)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	EXPECT_TRUE(configStorage->getAllConfirmedClients().empty());
}

TEST_F(ServerStorageTest, Storage_AddTwoClients_GetAllReturnsBoth)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const std::optional<ServerConfigStorage::ConnectionIdx> idx1 = configStorage->addConfirmedClientBinding(makeRandomBinding("client one"));
	const std::optional<ServerConfigStorage::ConnectionIdx> idx2 = configStorage->addConfirmedClientBinding(makeRandomBinding("client two"));
	ASSERT_TRUE(idx1.has_value());
	ASSERT_TRUE(idx2.has_value());

	const std::vector<ServerConfigStorage::ConfirmedClientListItem> clients = configStorage->getAllConfirmedClients();
	ASSERT_EQ(clients.size(), size_t{ 2 });

	const auto findByIdx = [&clients](ServerConfigStorage::ConnectionIdx idx) {
		return std::find_if(clients.begin(), clients.end(), [idx](const ServerConfigStorage::ConfirmedClientListItem& item) {
			return item.connectionIdx == idx;
		});
	};

	const auto client1 = findByIdx(*idx1);
	ASSERT_NE(client1, clients.end());
	EXPECT_EQ(client1->clientName, "client one");

	const auto client2 = findByIdx(*idx2);
	ASSERT_NE(client2, clients.end());
	EXPECT_EQ(client2->clientName, "client two");
}

TEST_F(ServerStorageTest, Storage_UpdateIdentificationHashes_ReturnsHashesForBothTypes)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	std::optional<uint32_t> readVersion;

	const ServerConfigStorage::ClientBinding binding1 = makeRandomBinding("client one");
	const ServerConfigStorage::ClientBinding binding2 = makeRandomBinding("client two");
	const std::optional<ServerConfigStorage::ConnectionIdx> idx1 = configStorage->addConfirmedClientBinding(ServerConfigStorage::ClientBinding{
		.clientName = binding1.clientName,
		.nsdIdentificationHash = binding1.nsdIdentificationHash.clone(),
		.nsdEncryptionKey = binding1.nsdEncryptionKey.clone(),
		.encryptedRequestIdentificationHash = binding1.encryptedRequestIdentificationHash.clone(),
		.remoteStaticKey = binding1.remoteStaticKey.clone(),
		.staticKeys = binding1.staticKeys.clone(),
	});
	const std::optional<ServerConfigStorage::ConnectionIdx> idx2 = configStorage->addConfirmedClientBinding(ServerConfigStorage::ClientBinding{
		.clientName = binding2.clientName,
		.nsdIdentificationHash = binding2.nsdIdentificationHash.clone(),
		.nsdEncryptionKey = binding2.nsdEncryptionKey.clone(),
		.encryptedRequestIdentificationHash = binding2.encryptedRequestIdentificationHash.clone(),
		.remoteStaticKey = binding2.remoteStaticKey.clone(),
		.staticKeys = binding2.staticKeys.clone(),
	});
	ASSERT_TRUE(idx1.has_value());
	ASSERT_TRUE(idx2.has_value());

	const auto findHash = [](const std::vector<Cryptography::HashResult>& hashes, const std::vector<ServerConfigStorage::ConnectionIdx>& ids, ServerConfigStorage::ConnectionIdx idx) -> const Cryptography::HashResult* {
		const auto it = std::find(ids.begin(), ids.end(), idx);
		if (it == ids.end())
		{
			return nullptr;
		}
		return &hashes[static_cast<size_t>(std::distance(ids.begin(), it))];
	};

	{
		std::vector<Cryptography::HashResult> hashes;
		std::vector<Cryptography::CipherKey> encryptionKeys;
		std::vector<ServerConfigStorage::ConnectionIdx> ids;
		size_t numAdded = 0;
		std::vector<size_t> indicesToRemove;
		configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, indicesToRemove, readVersion);

		ASSERT_EQ(numAdded, size_t{ 2 });
		ASSERT_EQ(hashes.size(), size_t{ 2 });
		ASSERT_EQ(encryptionKeys.size(), size_t{ 2 });
		ASSERT_EQ(ids.size(), size_t{ 2 });
		EXPECT_TRUE(indicesToRemove.empty());

		const Cryptography::HashResult* hash1 = findHash(hashes, ids, *idx1);
		const Cryptography::HashResult* hash2 = findHash(hashes, ids, *idx2);
		ASSERT_NE(hash1, nullptr);
		ASSERT_NE(hash2, nullptr);
		EXPECT_EQ(*hash1, binding1.nsdIdentificationHash);
		EXPECT_EQ(*hash2, binding2.nsdIdentificationHash);

		// calling it again with the same input should not add the same clients twice
		configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, indicesToRemove, readVersion);
		EXPECT_EQ(numAdded, size_t{ 0 });
		EXPECT_EQ(hashes.size(), size_t{ 2 });
		EXPECT_EQ(encryptionKeys.size(), size_t{ 2 });
		EXPECT_EQ(ids.size(), size_t{ 2 });
	}

	{
		std::vector<Cryptography::HashResult> hashes;
		std::vector<ServerConfigStorage::ConnectionIdx> ids;
		size_t numAdded = 0;
		std::vector<size_t> indicesToRemove;
		std::optional<uint32_t> encryptedRequestsReadVersion;
		configStorage->updateEncryptedRequestsIdentificationHashes(hashes, ids, numAdded, indicesToRemove, encryptedRequestsReadVersion);

		ASSERT_EQ(numAdded, size_t{ 2 });
		ASSERT_EQ(hashes.size(), size_t{ 2 });
		ASSERT_EQ(ids.size(), size_t{ 2 });

		const Cryptography::HashResult* hash1 = findHash(hashes, ids, *idx1);
		const Cryptography::HashResult* hash2 = findHash(hashes, ids, *idx2);
		ASSERT_NE(hash1, nullptr);
		ASSERT_NE(hash2, nullptr);
		EXPECT_EQ(*hash1, binding1.encryptedRequestIdentificationHash);
		EXPECT_EQ(*hash2, binding2.encryptedRequestIdentificationHash);
	}
}

TEST_F(ServerStorageTest, FreshStorage_ReadClientBindingVersion_DoesNotExistUntilFirstChange)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	EXPECT_FALSE(readClientBindingVersion().has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeRandomBinding("asdf"));
	ASSERT_TRUE(idx.has_value());

	const auto version = readClientBindingVersion();
	ASSERT_TRUE(version.has_value());
	EXPECT_EQ(*version, uint32_t{ 1 });

	ASSERT_TRUE(configStorage->removeConfirmedClientBinding(*idx));

	const auto versionAfterRemove = readClientBindingVersion();
	ASSERT_TRUE(versionAfterRemove.has_value());
	EXPECT_EQ(*versionAfterRemove, uint32_t{ 2 });
}

TEST_F(ServerStorageTest, DatabaseWithMaxVersion_AddConfirmedClientBinding_WrapsAroundOnOverflow)
{
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());
	}

	setClientBindingVersion(0xFFFFFFFF);

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeRandomBinding("asdf"));
	ASSERT_TRUE(idx.has_value());

	const auto version = readClientBindingVersion();
	ASSERT_TRUE(version.has_value());
	EXPECT_EQ(*version, uint32_t{ 0 });
}

TEST_F(ServerStorageTest, DatabaseWithBindings_ReopenStorage_ClientBindingVersionPersists)
{
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		const auto idx = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
		ASSERT_TRUE(idx.has_value());
		configStorage->addConfirmedClientBinding(makeRandomBinding("two"));
		ASSERT_TRUE(configStorage->removeConfirmedClientBinding(*idx));
	}

	const auto versionBefore = readClientBindingVersion();
	ASSERT_TRUE(versionBefore.has_value());
	EXPECT_EQ(*versionBefore, uint32_t{ 3 });

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto versionAfter = readClientBindingVersion();
	ASSERT_TRUE(versionAfter.has_value());
	EXPECT_EQ(*versionAfter, uint32_t{ 3 });
}

TEST_F(ServerStorageTest, DatabaseWithMatchingVersion_CallUpdateNsdIdentificationHashes_SkipsScan)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
	ASSERT_TRUE(idx1.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_TRUE(readVersion.has_value());

	const std::optional<uint32_t> lastKnownVersion = readVersion;
	numAdded = 0;
	toRemove.clear();

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(ids[0], *idx1);
	EXPECT_EQ(readVersion, lastKnownVersion);
}

TEST_F(ServerStorageTest, DatabaseWithStaleVersion_CallUpdateNsdIdentificationHashes_ScansAndBumpsReadVersion)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
	ASSERT_TRUE(idx1.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_TRUE(readVersion.has_value());
	const std::optional<uint32_t> staleVersion = readVersion;

	const auto idx2 = configStorage->addConfirmedClientBinding(makeRandomBinding("two"));
	ASSERT_TRUE(idx2.has_value());

	numAdded = 0;
	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 2 });
	EXPECT_EQ(ids[1], *idx2);
	EXPECT_TRUE(toRemove.empty());
	ASSERT_TRUE(readVersion.has_value());
	EXPECT_NE(readVersion, staleVersion);
}

TEST_F(ServerStorageTest, DatabaseWithoutVersionDb_CallUpdateNsdIdentificationHashes_ForceScans)
{
	// storage upgraded from a pre-version build, where the version DB is absent
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		const auto idx = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
		ASSERT_TRUE(idx.has_value());

		dropClientBindingVersionDb();
	}
	EXPECT_FALSE(readClientBindingVersion().has_value());

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(ids[0], uint32_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	EXPECT_FALSE(readVersion.has_value());
}

TEST_F(ServerStorageTest, DatabaseWithDroppedConfirmedDb_CallUpdateNsdIdentificationHashes_RescansAfterRecreation)
{
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		const auto idx = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
		ASSERT_TRUE(idx.has_value());

		dropConfirmedDb();
	}
	EXPECT_TRUE(readClientBindingVersion().has_value());

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	EXPECT_TRUE(hashes.empty());
	EXPECT_FALSE(readVersion.has_value());

	std::optional<ServerConfigStorage> reopenedStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(reopenedStorage.has_value());

	const auto idx = reopenedStorage->addConfirmedClientBinding(makeRandomBinding("one"));
	ASSERT_TRUE(idx.has_value());

	std::vector<Cryptography::HashResult> hashesAfterReadd;
	std::vector<Cryptography::CipherKey> encryptionKeysAfterReadd;
	std::vector<ServerConfigStorage::ConnectionIdx> idsAfterReadd;
	std::vector<size_t> toRemoveAfterReadd;
	size_t numAddedAfterReadd = 0;
	std::optional<uint32_t> readVersionAfterReadd;

	reopenedStorage->updateNsdIdentificationHashes(hashesAfterReadd, encryptionKeysAfterReadd, idsAfterReadd, numAddedAfterReadd, toRemoveAfterReadd, readVersionAfterReadd);
	EXPECT_EQ(numAddedAfterReadd, size_t{ 1 });
	ASSERT_EQ(hashesAfterReadd.size(), size_t{ 1 });
	EXPECT_EQ(idsAfterReadd[0], *idx);
	EXPECT_TRUE(toRemoveAfterReadd.empty());
	ASSERT_TRUE(readVersionAfterReadd.has_value());
}

TEST_F(ServerStorageTest, DatabaseWithMatchingVersion_CallUpdateEncryptedRequestsIdentificationHashes_SkipsScan)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
	ASSERT_TRUE(idx1.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateEncryptedRequestsIdentificationHashes(hashes, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_TRUE(readVersion.has_value());

	const std::optional<uint32_t> lastKnownVersion = readVersion;
	numAdded = 0;
	toRemove.clear();

	configStorage->updateEncryptedRequestsIdentificationHashes(hashes, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(ids[0], *idx1);
	EXPECT_EQ(readVersion, lastKnownVersion);
}

TEST_F(ServerStorageTest, DatabaseWithStaleVersion_CallUpdateEncryptedRequestsIdentificationHashes_ScansAndBumpsReadVersion)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
	ASSERT_TRUE(idx1.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateEncryptedRequestsIdentificationHashes(hashes, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_TRUE(readVersion.has_value());
	const std::optional<uint32_t> staleVersion = readVersion;

	const auto idx2 = configStorage->addConfirmedClientBinding(makeRandomBinding("two"));
	ASSERT_TRUE(idx2.has_value());

	numAdded = 0;
	configStorage->updateEncryptedRequestsIdentificationHashes(hashes, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 2 });
	EXPECT_EQ(ids[1], *idx2);
	EXPECT_TRUE(toRemove.empty());
	ASSERT_TRUE(readVersion.has_value());
	EXPECT_NE(readVersion, staleVersion);
}

TEST_F(ServerStorageTest, DatabaseWithoutVersionDb_CallUpdateEncryptedRequestsIdentificationHashes_ForceScans)
{
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		const auto idx = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
		ASSERT_TRUE(idx.has_value());

		dropClientBindingVersionDb();
	}
	EXPECT_FALSE(readClientBindingVersion().has_value());

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateEncryptedRequestsIdentificationHashes(hashes, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(ids[0], uint32_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	EXPECT_FALSE(readVersion.has_value());
}

TEST_F(ServerStorageTest, DatabaseWithDroppedConfirmedDb_CallUpdateEncryptedRequestsIdentificationHashes_RescansAfterRecreation)
{
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		const auto idx = configStorage->addConfirmedClientBinding(makeRandomBinding("one"));
		ASSERT_TRUE(idx.has_value());

		dropConfirmedDb();
	}
	EXPECT_TRUE(readClientBindingVersion().has_value());

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateEncryptedRequestsIdentificationHashes(hashes, ids, numAdded, toRemove, readVersion);
	EXPECT_EQ(numAdded, size_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	EXPECT_TRUE(hashes.empty());
	EXPECT_FALSE(readVersion.has_value());

	std::optional<ServerConfigStorage> reopenedStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(reopenedStorage.has_value());

	const auto idx = reopenedStorage->addConfirmedClientBinding(makeRandomBinding("one"));
	ASSERT_TRUE(idx.has_value());

	std::vector<Cryptography::HashResult> hashesAfterReadd;
	std::vector<ServerConfigStorage::ConnectionIdx> idsAfterReadd;
	std::vector<size_t> toRemoveAfterReadd;
	size_t numAddedAfterReadd = 0;
	std::optional<uint32_t> readVersionAfterReadd;

	reopenedStorage->updateEncryptedRequestsIdentificationHashes(hashesAfterReadd, idsAfterReadd, numAddedAfterReadd, toRemoveAfterReadd, readVersionAfterReadd);
	EXPECT_EQ(numAddedAfterReadd, size_t{ 1 });
	ASSERT_EQ(hashesAfterReadd.size(), size_t{ 1 });
	EXPECT_EQ(idsAfterReadd[0], *idx);
	EXPECT_TRUE(toRemoveAfterReadd.empty());
	ASSERT_TRUE(readVersionAfterReadd.has_value());
}
