// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "common_shared/cryptography/types/cipher_types.h"
#include "common_shared/cryptography/types/hash_types.h"
#include "common_shared/cryptography/types/hybrid_kem_types.h"
#include "common_shared/storage/lmdb_environment.h"

class ClientConfigStorage
{
public:
	struct ServerBinding
	{
		std::string serverName;
		Cryptography::HashResult nsdIdentificationHash;
		Cryptography::CipherKey nsdEncryptionKey;
		Cryptography::HashResult encryptedRequestIdentificationHash;
		Cryptography::HybridPublicKey remoteStaticKey;
		Cryptography::HybridKeypair staticKeys;

		// the field is ignored when adding the record
		uint8_t serverIdx = 0;
	};

	enum class IdentificationTagType : uint8_t
	{
		Nsd = 0,
		EncryptedRequest = 1
	};

	struct ServerIdentificationHashData
	{
		Cryptography::HashResult hash;
		std::optional<Cryptography::CipherKey> encryptionKey;
		uint8_t serverIdx;
	};

	using ServerId = std::array<std::byte, 16>;

	struct ConfirmedServerListItem
	{
		ServerId serverId;
		std::string serverName;
	};

public:
	ClientConfigStorage(ClientConfigStorage&&) noexcept = default;

	[[nodiscard]] static std::optional<ClientConfigStorage> openStorage(const std::filesystem::path& storageRootPath) noexcept;

	bool addConfirmedServerBinding(const ServerId& serverId, const ServerBinding& binding) noexcept;
	// returns server idx that needs to be used to clean sent files cache of this server
	[[nodiscard]] std::optional<uint8_t> removeConfirmedServerBinding(const ServerId& serverId) noexcept;
	[[nodiscard]] std::optional<ServerBinding> getConfirmedServerBinding(const ServerId& serverId) noexcept;
	[[nodiscard]] std::vector<ConfirmedServerListItem> getAllConfirmedServers() noexcept;
	[[nodiscard]] bool hasConfirmedServerBinding(const ServerId& serverId) noexcept;

	void getAllIdentificationHashes(IdentificationTagType tagType, std::vector<ServerIdentificationHashData>& result);

	// we don't filter out files for servers above 64 (for performance considerations)
	[[nodiscard]] uint64_t getConfirmedServersAsBitmask() noexcept;

private:
	explicit ClientConfigStorage(Lmdb::ReadWriteEnvironment&& mEnvironment) noexcept;

private:
	Lmdb::ReadWriteEnvironment mEnvironment;
};

class ClientSentFilesStorage
{
public:
	struct ActivityJournalRecord
	{
		enum class Type : uint8_t
		{
			Unknown = 0,
			FoundServer,
			NoServers,
			UnknownServer,
			CheckForNewFiles,
			Start,
			Continuation,
			EndError,
			EndSuccessfully,
		};

		uint64_t timestampMs = 0;
		uint64_t bytesTransferred = 0;
		uint32_t filesCount = 0;
		Type type = Type::Unknown;
		std::string additionalInfo = {};

		[[nodiscard]] std::string asString() const noexcept;
		static uint64_t convertTimeToMs(const std::chrono::system_clock::time_point& timePoint) noexcept;
	};

public:
	ClientSentFilesStorage(ClientSentFilesStorage&&) noexcept = default;

	[[nodiscard]] static std::optional<ClientSentFilesStorage> openStorage(const std::filesystem::path& storageRootPath) noexcept;

	bool addSentFiles(uint8_t serverIdx, const std::vector<std::filesystem::path>& newSentFiles, const std::filesystem::path& partiallySentPath, uint64_t partiallySentData, const std::vector<std::filesystem::path>& rejectedPartialFiles) noexcept;
	void filterOutSentFiles(uint8_t serverIdx, std::vector<std::filesystem::path>& inOutPaths) noexcept;
	void sortForwardPartiallySentFiles(uint8_t serverIdx, std::vector<std::filesystem::path>& inOutPaths, std::vector<uint64_t>& outPreviouslySentBytes) noexcept;
	void deleteServer(uint8_t serverIdx) noexcept;

	void truncateLastActivityJournalRecords(uint64_t oldestTimestampToLeaveMs) noexcept;
	bool addActivityJournalRecord(ActivityJournalRecord&& newRecord) noexcept;
	// outEndIdx points to the element after the last
	[[nodiscard]] std::vector<ActivityJournalRecord> getLastActivityJournalRecords(uint32_t recordsCount, uint32_t& outEndIdx) noexcept;
	// endIdx is non-inclusive
	[[nodiscard]] std::vector<ActivityJournalRecord> getActivityJournalRecords(uint32_t beginIdx, uint32_t endIdx) noexcept;
	// returns 0 if none found
	[[nodiscard]] uint64_t getLastSuccessfulSyncTimestampMs() noexcept;
	// first - how many files are not backed up to all configured servers, second - how many files are not backed up to any server
	[[nodiscard]] std::pair<size_t, size_t> countUnsentFiles(uint64_t serversBitmask, const std::vector<std::filesystem::path>& rootRelativePaths) noexcept;

	// two calls to this function should never return the same key index for the same server, unless the period shifts
	[[nodiscard]] std::optional<uint32_t> consumeNextIdentificationKeyIndicesInPeriod(uint8_t serverIdx, ClientConfigStorage::IdentificationTagType tagType, uint32_t currentPeriodIndex, uint32_t count) noexcept;

private:
	explicit ClientSentFilesStorage(Lmdb::ReadWriteEnvironment&& mEnvironment) noexcept;

private:
	Lmdb::ReadWriteEnvironment mEnvironment;
};
