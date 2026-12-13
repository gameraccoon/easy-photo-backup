// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <utility>

#include <gtest/gtest.h>

#include "common_shared/serialization/number_serialization.h"
#include "common_shared/storage/lmdb_cleanup.h"
#include "common_shared/storage/lmdb_cursor.h"
#include "common_shared/storage/lmdb_database.h"
#include "common_shared/storage/lmdb_environment.h"
#include "common_shared/storage/lmdb_helpers.h"
#include "common_shared/storage/lmdb_transaction.h"
#include "common_shared/storage/storage_updater.h"

class StorageUpdaterTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_storage_updater";
	static constexpr std::array<std::byte, 1> VERSION_KEY = { std::byte(0x00) };
	static constexpr std::array<std::byte, 1> TEST_KEY = { std::byte(0x42) };

	void SetUp() override
	{
		auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
		ASSERT_TRUE(env.isValid());

		auto transaction = Lmdb::ReadWriteTransaction::create(*env);
		ASSERT_TRUE(transaction.isValid());

		auto db = Lmdb::ReadWriteDatabase::open(*transaction, "test_db");
		ASSERT_TRUE(db.isValid());

		EXPECT_EQ(Lmdb::ReturnCode::Success, Lmdb::commitTransactionNoCursors(std::move(*transaction)));
	}

	void TearDown() override
	{
		{
			auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
			ASSERT_TRUE(env.isValid());

			auto result = env->checkForStaleReaders();
			ASSERT_TRUE(result.isValid());
			EXPECT_EQ(0, *result);
		}

		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	void setStorageVersion(int version)
	{
		auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
		if (env.isError())
		{
			FAIL() << "Could not open test environment";
		}

		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(*env, "version");
		if (wrapper.isError()) [[unlikely]]
		{
			FAIL() << "Could not open/crate 'version' database to set the database version";
		}

		std::array<std::byte, sizeof(StorageUpdater::VersionType)> versionValue;
		Serialization::writeUint32(versionValue, static_cast<StorageUpdater::VersionType>(version));
		Lmdb::ReturnCode returnCode = wrapper->database.put(VERSION_KEY, versionValue);
		if (returnCode != Lmdb::ReturnCode::Success)
		{
			FAIL() << "Could not write test version";
		}
		returnCode = wrapper->commitTransactionNoCursors();
		if (returnCode != Lmdb::ReturnCode::Success)
		{
			FAIL() << "Could not commit the transaction with the new test version";
		}
	}

	int getStorageVersion()
	{
		auto env = Lmdb::ReadOnlyEnvironment::open(TEST_DATA_PATH, 10);
		if (env.isError())
		{
			ADD_FAILURE() << "Could not open test environment";
			return 0;
		}

		Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(*env, "version");
		if (wrapper.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open 'version' database to get database version";
			return 0;
		}

		std::array<std::byte, sizeof(StorageUpdater::VersionType)> value;
		size_t readBytes;
		if (wrapper->database.get(VERSION_KEY, value, readBytes) != Lmdb::ReturnCode::Success)
		{
			ADD_FAILURE() << "Could not get database version";
			return 0;
		}
		EXPECT_EQ(readBytes, sizeof(StorageUpdater::VersionType));
		return Serialization::readUint32(value);
	}

	void setTestValue(int newValue)
	{
		auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
		if (env.isError())
		{
			FAIL() << "Could not open test environment";
		}

		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(*env, "test_db");
		if (wrapper.isError()) [[unlikely]]
		{
			FAIL() << "Could not open/crate 'test_db' database to set test value";
		}

		std::array<std::byte, 2> value;
		Serialization::writeUint16(value[0], value[1], static_cast<uint16_t>(newValue));
		if (wrapper->database.put(TEST_KEY, value) != Lmdb::ReturnCode::Success)
		{
			FAIL() << "Could not set test value";
		}

		Lmdb::ReturnCode returnCode = wrapper->commitTransactionNoCursors();
		if (returnCode != Lmdb::ReturnCode::Success)
		{
			FAIL() << "Could not commit the transaction with the new test value";
		}
	}

	int getTestValue()
	{
		auto env = Lmdb::ReadOnlyEnvironment::open(TEST_DATA_PATH, 10);
		if (env.isError())
		{
			ADD_FAILURE() << "Could not open test environment";
			return 0;
		}

		Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(*env, "test_db");
		if (wrapper.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open 'test_db' database to get test value";
			return 0;
		}

		std::array<std::byte, 2> value;
		size_t readBytes;
		if (wrapper->database.get(TEST_KEY, value, readBytes) != Lmdb::ReturnCode::Success)
		{
			ADD_FAILURE() << "Could not get test value";
			return 0;
		}
		EXPECT_EQ(readBytes, size_t(2));
		return Serialization::readUint16(value[0], value[1]);
	}

	static StorageUpdater::UpdateResult writeTestValue(Lmdb::ReadWriteEnvironment& environment, uint16_t newValue, bool reportSuccess)
	{
		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, "test_db");
		if (wrapper.isError()) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithoutTransaction();
		}

		std::array<std::byte, 2> value;
		Serialization::writeUint16(value[0], value[1], newValue);
		if (wrapper->database.put(TEST_KEY, value) != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithTransaction(std::move(wrapper->transaction));
		}

		if (!reportSuccess)
		{
			return StorageUpdater::UpdateResult::failureWithTransaction(std::move(wrapper->transaction));
		}
		return StorageUpdater::UpdateResult::successWithTransaction(std::move(wrapper->transaction));
	}

	static StorageUpdater::UpdateResult updateTestValue(Lmdb::ReadWriteEnvironment& environment, auto makeNewValue)
	{
		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, "test_db");
		if (wrapper.isError()) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithoutTransaction();
		}

		std::array<std::byte, 2> value;
		size_t readBytes;
		if (wrapper->database.get(TEST_KEY, value, readBytes) != Lmdb::ReturnCode::Success || readBytes != value.size()) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithTransaction(std::move(wrapper->transaction));
		}

		const uint16_t newValue = makeNewValue(Serialization::readUint16(value[0], value[1]));
		Serialization::writeUint16(value[0], value[1], newValue);
		if (wrapper->database.put(TEST_KEY, value) != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithTransaction(std::move(wrapper->transaction));
		}

		return StorageUpdater::UpdateResult::successWithTransaction(std::move(wrapper->transaction));
	}

	static StorageUpdater::UpdateResult writeTestValueWithCursor(Lmdb::ReadWriteEnvironment& environment, uint16_t newValue, bool reportSuccess)
	{
		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, "test_db");
		if (wrapper.isError()) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithoutTransaction();
		}

		Lmdb::Result<Lmdb::ReadWriteCursor> cursor = Lmdb::ReadWriteCursor::open(wrapper->transaction, wrapper->database);
		if (cursor.isError()) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithTransaction(std::move(wrapper->transaction));
		}

		std::array<std::byte, 2> value;
		Serialization::writeUint16(value[0], value[1], newValue);
		if (cursor->jumpToKey(TEST_KEY) != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithTransactionAndRwCursor(std::move(wrapper->transaction), cursor.consumeResult());
		}
		if (cursor->setValue(TEST_KEY, value) != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return StorageUpdater::UpdateResult::failureWithTransactionAndRwCursor(std::move(wrapper->transaction), cursor.consumeResult());
		}

		if (!reportSuccess)
		{
			return StorageUpdater::UpdateResult::failureWithTransactionAndRwCursor(std::move(wrapper->transaction), cursor.consumeResult());
		}
		return StorageUpdater::UpdateResult::successWithTransactionAndRwCursor(std::move(wrapper->transaction), cursor.consumeResult());
	}
};

TEST_F(StorageUpdaterTest, StorageWithoutVersionDb_RunThroughUpdater_Fails)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	StorageUpdater updater;
	updater.registerInitialVersion(0);

	EXPECT_FALSE(updater.updateStorage(*env));
}

TEST_F(StorageUpdaterTest, StorageWithLatestVersionAndAlsoInitial_RunThroughUpdater_Succeeds)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(0);
	StorageUpdater updater;
	updater.registerInitialVersion(0);

	EXPECT_TRUE(updater.updateStorage(*env));
	EXPECT_EQ(getStorageVersion(), 0);
}

TEST_F(StorageUpdaterTest, StorageWithLatestNonZeroVersionAlsoInitial_RunThroughUpdater_Succeeds)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(568240);
	StorageUpdater updater;
	updater.registerInitialVersion(568240);

	EXPECT_TRUE(updater.updateStorage(*env));
	EXPECT_EQ(getStorageVersion(), 568240);
}

TEST_F(StorageUpdaterTest, StorageWithLatestVersionWhileHavingUpdaters_RunThroughUpdater_Succeeds)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(1);
	setTestValue(10);
	StorageUpdater updater;
	updater.registerInitialVersion(0);
	updater.registerUpdateFunction(1, [](auto& env) {
		return writeTestValue(env, 20, true);
	});

	EXPECT_TRUE(updater.updateStorage(*env));

	EXPECT_EQ(getTestValue(), 10);
	EXPECT_EQ(getStorageVersion(), 1);
}

TEST_F(StorageUpdaterTest, StorageWithInitialVersionAndOneUpdater_RunThroughUpdater_RunsTheUpdaterAndSucceedsWithNewVersion)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(0);
	StorageUpdater updater;
	updater.registerInitialVersion(0);
	updater.registerUpdateFunction(1, [](auto& env) {
		return writeTestValue(env, 10, true);
	});

	EXPECT_TRUE(updater.updateStorage(*env));

	EXPECT_EQ(getTestValue(), 10);
	EXPECT_EQ(getStorageVersion(), 1);
}

TEST_F(StorageUpdaterTest, StorageWithVersionInTheMiddleAndMultipleUpdaters_RunThroughUpdater_RunsOnlyUpdatersAfter)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(3);
	setTestValue(10);
	StorageUpdater updater;
	updater.registerInitialVersion(2);
	updater.registerUpdateFunction(3, [](auto& env) {
		return writeTestValue(env, 1, true);
	});
	updater.registerUpdateFunction(4, [](auto& env) {
		return updateTestValue(env, [](uint16_t value) { return static_cast<uint16_t>(value * 2); });
	});
	updater.registerUpdateFunction(5, [](auto& env) {
		return updateTestValue(env, [](uint16_t value) { return static_cast<uint16_t>(value * 3); });
	});

	EXPECT_TRUE(updater.updateStorage(*env));

	EXPECT_EQ(getTestValue(), 60);
	EXPECT_EQ(getStorageVersion(), 5);
}

TEST_F(StorageUpdaterTest, StorageWithUnknownVersion_RunThroughUpdater_FailsWithoutChangingAnything)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(5);
	setTestValue(10);
	StorageUpdater updater;
	updater.registerInitialVersion(0);
	updater.registerUpdateFunction(1, [](auto& env) {
		return writeTestValue(env, 20, true);
	});

	EXPECT_FALSE(updater.updateStorage(*env));

	EXPECT_EQ(getTestValue(), 10);
	EXPECT_EQ(getStorageVersion(), 5);
}

TEST_F(StorageUpdaterTest, StorageWithFailedUpdater_RunThroughUpdater_StopsChainAndKeepsLastSuccessfulStep)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(0);
	setTestValue(10);
	StorageUpdater updater;
	updater.registerInitialVersion(0);
	updater.registerUpdateFunction(1, [](auto& env) {
		return writeTestValue(env, 20, true);
	});
	updater.registerUpdateFunction(2, [](auto& env) {
		return writeTestValue(env, 30, false);
	});
	updater.registerUpdateFunction(3, [](auto& env) {
		return writeTestValue(env, 40, true);
	});

	EXPECT_FALSE(updater.updateStorage(*env));

	EXPECT_EQ(getTestValue(), 20);
	EXPECT_EQ(getStorageVersion(), 1);
}

TEST_F(StorageUpdaterTest, StorageWithCursorUpdater_RunThroughUpdater_CommitsCursorChanges)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(0);
	setTestValue(10);
	StorageUpdater updater;
	updater.registerInitialVersion(0);
	updater.registerUpdateFunction(1, [](auto& env) {
		return writeTestValueWithCursor(env, 42, true);
	});

	EXPECT_TRUE(updater.updateStorage(*env));

	EXPECT_EQ(getTestValue(), 42);
	EXPECT_EQ(getStorageVersion(), 1);
}

TEST_F(StorageUpdaterTest, StorageWithFailingCursorUpdater_RunThroughUpdater_AbortsCursorChanges)
{
	auto env = Lmdb::ReadWriteEnvironment::open(TEST_DATA_PATH, 10);
	if (env.isError())
	{
		FAIL() << "Could not open test environment";
	}
	setStorageVersion(0);
	setTestValue(10);
	StorageUpdater updater;
	updater.registerInitialVersion(0);
	updater.registerUpdateFunction(1, [](auto& env) {
		return writeTestValueWithCursor(env, 42, false);
	});

	EXPECT_FALSE(updater.updateStorage(*env));

	EXPECT_EQ(getTestValue(), 10);
	EXPECT_EQ(getStorageVersion(), 0);
}
