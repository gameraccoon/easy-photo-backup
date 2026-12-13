// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <common_shared/storage/lmdb_cursor.h>
#include <common_shared/storage/lmdb_environment.h>
#include <common_shared/storage/lmdb_transaction.h>

// The class assumes that the LMDB Environment that is being updated contains a named database
// called 'version' which contains only one record with a one byte key 0x00 that contains
// a 4 byte number as a value.
// The number typically only grows with time, but this is not a technical requirement.
class StorageUpdater
{
public:
	using VersionType = uint32_t;
	static constexpr VersionType InvalidVersion = std::numeric_limits<VersionType>::max();

	struct UpdateResult
	{
		bool isSuccess = false;
		// the transaction in which the changes were made,
		// needs to be provided back, so the code can commit the version change
		std::unique_ptr<Lmdb::ReadWriteTransaction> transaction;
		// cursors to be closed when committing or aborting the transaction
		// this is due to LMDB being really picky about the order of things being closed
		std::vector<std::unique_ptr<Lmdb::Cursor>> usedCursors;

		// some wrappers for common cases
		static UpdateResult successWithTransaction(Lmdb::ReadWriteTransaction&& txn) noexcept;
		static UpdateResult failureWithoutTransaction() noexcept;
		static UpdateResult failureWithTransaction(Lmdb::ReadWriteTransaction&& txn) noexcept;
		static UpdateResult successWithTransactionAndRwCursor(Lmdb::ReadWriteTransaction&& txn, Lmdb::ReadWriteCursor&& cursor) noexcept;
		static UpdateResult failureWithTransactionAndRwCursor(Lmdb::ReadWriteTransaction&& txn, Lmdb::ReadWriteCursor&& cursor) noexcept;
	};

	using UpdateFunction = UpdateResult (*)(Lmdb::ReadWriteEnvironment& /*environment*/);

	// this function should be called before registering any updaters
	void registerInitialVersion(VersionType versionNumber) noexcept;

	// this function should be sequentially called for all version upgrade steps that can possibly apply
	// it should be called in order of their applications (they won't be sorted by version number)
	// the provided version number, is the version it updates to
	void registerUpdateFunction(VersionType versionNumber, UpdateFunction function) noexcept;

	// the version will be read, then every updater after the version will be applied
	// (not necessary following version numbers, read above)
	// returns true if successfully updated to the latest version (or already was on the latest version)
	// returns false if any error occurred
	[[nodiscard]] bool updateStorage(Lmdb::ReadWriteEnvironment&) noexcept;

private:
	std::vector<std::pair<VersionType, UpdateFunction>> mUpdateFunctions;
	VersionType mLatestVersion = InvalidVersion;
};
