// Copyright (C) Pavel Grebnev 2026, 2027
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/nsd_client_hashes.h"

#include "server_shared/server_storage.h"

namespace ServerShared
{
	HiddenNsdServer::InitHashesAndTagsFn makeNsdClientHashesInit(ServerConfigStorage& configStorage)
	{
		return [&configStorage](int32_t currentPeriodIndex, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap, std::optional<uint32_t>& lastReadVersion) {
			std::vector<size_t> indicesToRemove;
			size_t numAdded;
			lastReadVersion.reset();
			configStorage.updateNsdIdentificationHashes(clientHashes, encryptionKeys, clientIndices, numAdded, indicesToRemove, lastReadVersion);

			const int32_t firstPeriodIndexToPopulate = currentPeriodIndex - 1;
			const int32_t lastPeriodIndexToPopulate = currentPeriodIndex + 1;
			for (uint32_t clientIdx = 0; clientIdx < clientHashes.size(); ++clientIdx)
			{
				const std::optional<std::array<uint32_t, 3>> tagIndexesInPeriods = configStorage.getFirstIdentificationKeyIndexesInPeriods(clientIndices[clientIdx], ServerConfigStorage::IdentificationTagType::Nsd, currentPeriodIndex);
				if (tagIndexesInPeriods)
				{
					tagMap.appendOneClientTagsForPeriods(clientHashes[clientIdx], clientIdx, firstPeriodIndexToPopulate, lastPeriodIndexToPopulate, *tagIndexesInPeriods);
				}
				else
				{
					reportReleaseError("Could not read or create tag indexes, don't initialize the client");
				}
			}
		};
	}

	HiddenNsdServer::UpdateHashesFn makeNsdClientHashesUpdater(ServerConfigStorage& configStorage)
	{
		return [&configStorage](HiddenNsdServer::ClientHashes& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientHashIds& clientIndices, size_t& outNumClientsAdded, std::vector<size_t>& clientsToRemove, std::optional<uint32_t>& lastReadVersion) {
			configStorage.updateNsdIdentificationHashes(clientHashes, encryptionKeys, clientIndices, outNumClientsAdded, clientsToRemove, lastReadVersion);
		};
	}
} // namespace ServerShared
