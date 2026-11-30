// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/encrypted_request_identification_tags.h"

#include <algorithm>
#include <utility>

#include "server_shared/server_storage.h"

namespace ServerShared
{
	EncryptedRequestIdentificationTags::EncryptedRequestIdentificationTags(
		ServerConfigStorage& configStorage,
		const size_t tagsPerPeriod,
		CurrentPeriodFn currentPeriodFn
	)
		: mConfigStorage(configStorage)
		, mCurrentPeriodFn(std::move(currentPeriodFn))
		, mTags(tagsPerPeriod)
	{
	}

	void EncryptedRequestIdentificationTags::resetFromStorage()
	{
		mClientHashes.clear();
		mClientIndices.clear();
		mClientsToRemove.clear();

		size_t numAdded = 0;
		std::vector<size_t> clientsToRemove;
		mConfigStorage.updateIdentificationHashes(ServerConfigStorage::IdentificationTagType::EncryptedRequest, mClientHashes, mClientIndices, numAdded, clientsToRemove);

		mCurrentTagPeriod = mCurrentPeriodFn();
		mTags.resetMap(mClientHashes, mCurrentTagPeriod);
	}

	void EncryptedRequestIdentificationTags::update() noexcept
	{
		// we never move back in time, if the clocks drift back we keep the last used period
		// periods are also measured in days or at least hours, so 32bit overflow is not
		// something we should be concerned about
		const int32_t lastPeriodIndex = mCurrentTagPeriod;
		const int32_t currentPeriodIndex = std::max(mCurrentPeriodFn(), lastPeriodIndex);

		size_t numAddedClients = 0;
		mConfigStorage.updateIdentificationHashes(ServerConfigStorage::IdentificationTagType::EncryptedRequest, mClientHashes, mClientIndices, numAddedClients, mClientsToRemove);

		std::scoped_lock lock(mTagsMutex);
		Cryptography::IdentificationTagsUtils::processClientModificationRequests(mClientHashes, mTags, lastPeriodIndex, currentPeriodIndex, numAddedClients, mClientsToRemove);

		if (currentPeriodIndex > lastPeriodIndex)
		{
			Cryptography::IdentificationTagsUtils::applyPendingRemovals(mClientHashes, mClientIndices, mTags, std::move(mClientsToRemove));
			mTags.updateTagMap(mClientHashes, lastPeriodIndex, currentPeriodIndex);
			mCurrentTagPeriod = currentPeriodIndex;
		}
	}
} // namespace ServerShared
