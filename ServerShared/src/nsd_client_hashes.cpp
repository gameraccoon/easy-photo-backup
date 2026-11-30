// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/nsd_client_hashes.h"

#include "server_shared/server_storage.h"

namespace ServerShared
{
	HiddenNsdServer::UpdateHashesFn makeNsdClientHashesUpdater(ServerConfigStorage& configStorage)
	{
		return [&configStorage](HiddenNsdServer::ClientHashes& clientHashes, HiddenNsdServer::ClientHashIds& clientIndices, size_t& outNumClientsAdded, std::vector<size_t>& clientsToRemove) {
			configStorage.updateIdentificationHashes(ServerConfigStorage::IdentificationTagType::Nsd, clientHashes, clientIndices, outNumClientsAdded, clientsToRemove);
		};
	}
} // namespace ServerShared
