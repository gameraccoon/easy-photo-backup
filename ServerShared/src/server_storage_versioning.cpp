// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/server_storage_versioning.h"

#include "common_shared/storage/storage_updater.h"

namespace ServerStorageVersioning
{
	static constexpr Lmdb::StorageUpdater::VersionType ClientConfigStorageVersion = 0;

	Lmdb::StorageUpdater createServerConfigStorageUpdater() noexcept
	{
		Lmdb::StorageUpdater updater(ClientConfigStorageVersion);
		updater.registerInitialVersion(0);

		// new updaters go above this line
		return updater;
	}
}
