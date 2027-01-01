// Copyright (C) Pavel Grebnev 2026, 2027
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

#include "common_shared/cryptography/types/hash_types.h"
#include "common_shared/cryptography/utils/identification_tags.h"

class ServerConfigStorage;

namespace ServerShared
{
	class EncryptedRequestIdentificationTags
	{
	public:
		using CurrentPeriodFn = std::function<int32_t()>;

		explicit EncryptedRequestIdentificationTags(
			ServerConfigStorage& configStorage,
			size_t tagsPerPeriod,
			CurrentPeriodFn currentPeriodFn = &Cryptography::IdentificationTagsUtils::getCurrentDayIndex
		);

		void resetFromStorage();

		void update() noexcept;

		Cryptography::IdentificationTagMap& tagMap() noexcept { return mTags; }
		std::mutex& tagMapMutex() noexcept { return mTagsMutex; }
		[[nodiscard]] const std::vector<Cryptography::HashResult>& clientHashes() const noexcept { return mClientHashes; }
		[[nodiscard]] const std::vector<uint32_t>& clientIndices() const noexcept { return mClientIndices; }
		[[nodiscard]] int32_t currentTagPeriod() const noexcept { return mCurrentTagPeriodIndex; }

	private:
		ServerConfigStorage& mConfigStorage;
		CurrentPeriodFn mCurrentPeriodFn;
		int32_t mCurrentTagPeriodIndex = 0;
		std::vector<Cryptography::HashResult> mClientHashes;
		std::vector<uint32_t> mClientIndices;
		std::vector<size_t> mClientsToRemove;
		std::optional<uint32_t> mLastReadBindingVersion;
		Cryptography::IdentificationTagMap mTags;
		std::mutex mTagsMutex;
	};
} // namespace ServerShared
