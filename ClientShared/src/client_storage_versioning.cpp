// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/client_storage_versioning.h"

#include "common_shared/storage/storage_updater.h"

namespace ClientStorageVersioning
{
	static constexpr Lmdb::StorageUpdater::VersionType ClientConfigStorageVersion = 0;
	static constexpr Lmdb::StorageUpdater::VersionType ClientSentFilesStorageVersion = 0;

	Lmdb::StorageUpdater createClientConfigStorageUpdater() noexcept
	{
		Lmdb::StorageUpdater updater(ClientConfigStorageVersion);
		updater.registerInitialVersion(0);

		// new updaters go above this line
		return updater;
	}

	Lmdb::StorageUpdater createClientSentFilesStorageUpdater() noexcept
	{
		Lmdb::StorageUpdater updater(ClientSentFilesStorageVersion);
		updater.registerInitialVersion(0);

		// new updaters go above this line
		return updater;
	}
} // namespace ClientStorageVersioning
