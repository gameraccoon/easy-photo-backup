// Copyright (C) Pavel Grebnev 2026, 2027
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
		mLastReadBindingVersion.reset();
		mConfigStorage.updateEncryptedRequestsIdentificationHashes(mClientHashes, mClientIndices, numAdded, clientsToRemove, mLastReadBindingVersion);

		mCurrentTagPeriodIndex = mCurrentPeriodFn();

		const int32_t firstPeriodIndexToPopulate = mCurrentTagPeriodIndex - 1;
		const int32_t lastPeriodIndexToPopulate = mCurrentTagPeriodIndex + 1;
		for (uint32_t clientIdx = 0; clientIdx < mClientHashes.size(); ++clientIdx)
		{
			const std::optional<std::array<uint32_t, 3>> tagIndexesInPeriods = mConfigStorage.getFirstIdentificationKeyIndexesInPeriods(mClientIndices[clientIdx], ServerConfigStorage::IdentificationTagType::EncryptedRequest, mCurrentTagPeriodIndex);
			if (tagIndexesInPeriods)
			{
				mTags.appendOneClientTagsForPeriods(mClientHashes[clientIdx], clientIdx, firstPeriodIndexToPopulate, lastPeriodIndexToPopulate, *tagIndexesInPeriods);
			}
			else
			{
				reportReleaseError("Could not read or create tag indexes, don't initialize the client");
			}
		}
	}

	void EncryptedRequestIdentificationTags::update() noexcept
	{
		// we never move back in time, if the clocks drift back we keep the last used period
		// periods are also measured in days or at least hours, so 32bit overflow is not
		// something we should be concerned about
		const int32_t lastPeriodIndex = mCurrentTagPeriodIndex;
		const int32_t currentPeriodIndex = std::max(mCurrentPeriodFn(), lastPeriodIndex);

		size_t numAddedClients = 0;
		mConfigStorage.updateEncryptedRequestsIdentificationHashes(mClientHashes, mClientIndices, numAddedClients, mClientsToRemove, mLastReadBindingVersion);

		std::scoped_lock lock(mTagsMutex);
		Cryptography::IdentificationTagsUtils::processClientModificationRequests(mClientHashes, mTags, lastPeriodIndex, currentPeriodIndex, numAddedClients, mClientsToRemove);

		if (currentPeriodIndex > lastPeriodIndex)
		{
			Cryptography::IdentificationTagsUtils::applyPendingRemovals(mClientHashes, mClientIndices, mTags, std::move(mClientsToRemove));
			mTags.updateTagMap(mClientHashes, lastPeriodIndex, currentPeriodIndex);
			mCurrentTagPeriodIndex = currentPeriodIndex;
		}
	}
} // namespace ServerShared
