// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/server_storage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

#include "common_shared/cryptography/utils/random.h"
#include "common_shared/debug/assert.h"
#include "common_shared/serialization/number_serialization.h"
#include "common_shared/serialization/serialization_helpers.h"
#include "common_shared/storage/lmdb_cleanup.h"
#include "common_shared/storage/lmdb_helpers.h"

#include "server_shared/server_storage_versioning.h"

namespace ServerStorageInternal
{
	static constexpr std::string_view ServerConfigStorageEnviromentName = "server_config_storage";
	static constexpr std::zstring_view ConfirmedDatabaseName = "confirmed";
	static constexpr std::zstring_view ConfigDatabaseName = "config";
	static constexpr std::zstring_view IdentificationTagIndicesDatabaseName = "tagIndices";
	static constexpr std::zstring_view ClientBindingVersionDatabaseName = "clientBindingVersion";
	static constexpr std::array<std::byte, 1> ClientBindingVersionKey = { std::byte(0x00) };
	static constexpr std::string_view ServerIdKey = "server_id";

	[[nodiscard]] static bool incrementClientBindingVersion(Lmdb::ReadWriteTransaction& transaction) noexcept
	{
		Lmdb::Result<Lmdb::ReadWriteDatabase> databaseResult = Lmdb::ReadWriteDatabase::open(transaction, ClientBindingVersionDatabaseName);
		if (databaseResult.isError())
		{
			return false;
		}

		Lmdb::ReadWriteDatabase&& database = databaseResult.consumeResult();

		std::array<std::byte, sizeof(uint32_t)> value;
		size_t bytesRead = 0;
		uint32_t currentValue = 0;
		const Lmdb::ReturnCode returnCode = database.get(ClientBindingVersionKey, value, bytesRead);
		if (returnCode == Lmdb::ReturnCode::Success)
		{
			if (bytesRead != value.size()) [[unlikely]]
			{
				reportDebugError("Unexpected client binding version value size {}", bytesRead);
				return false;
			}

			currentValue = Serialization::readUint32(value);
		}
		else if (returnCode != Lmdb::ReturnCode::NotFound) [[unlikely]]
		{
			reportDebugError("Could not read client binding version");
			return false;
		}

		// wraps around to 0 on overflow
		Serialization::writeUint32(value, currentValue + 1);
		const Lmdb::ReturnCode putReturnCode = database.put(ClientBindingVersionKey, value);
		if (putReturnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			reportDebugError("Could not write client binding version");
			return false;
		}

		return true;
	}

	static std::optional<uint32_t> readClientBindingVersion(Lmdb::ReadOnlyTransaction& transaction) noexcept
	{
		std::optional<uint32_t> readVersion;
		{
			Lmdb::Result<Lmdb::ReadOnlyDatabase> versionDbResult = Lmdb::ReadOnlyDatabase::open(transaction, ClientBindingVersionDatabaseName);
			if (versionDbResult.isError())
			{
				if (versionDbResult.getError() != Lmdb::ReturnCode::NotFound) [[unlikely]]
				{
					reportDebugError("Could not open the client binding version database");
				}
			}
			else
			{
				Lmdb::ReadOnlyDatabase versionDatabase = versionDbResult.consumeResult();
				std::array<std::byte, sizeof(uint32_t)> value;
				size_t bytesRead = 0;
				const Lmdb::ReturnCode returnCode = versionDatabase.get(ClientBindingVersionKey, value, bytesRead);
				if (returnCode == Lmdb::ReturnCode::Success)
				{
					if (bytesRead != value.size()) [[unlikely]]
					{
						reportDebugError("Unexpected client binding version value size {}", bytesRead);
					}
					else
					{
						readVersion = Serialization::readUint32(value);
					}
				}
				else if (returnCode != Lmdb::ReturnCode::NotFound) [[unlikely]]
				{
					reportDebugError("Could not read client binding version");
				}
			}
		}
		return readVersion;
	}
} // namespace ServerStorageInternal

std::optional<ServerConfigStorage> ServerConfigStorage::openStorage(const std::filesystem::path& storageRootPath) noexcept
{
	static constexpr size_t maxNamedDatabases = 5;

	Lmdb::StorageUpdater updater = ServerStorageVersioning::createServerConfigStorageUpdater();

	std::filesystem::path dbPath = storageRootPath / ServerStorageInternal::ServerConfigStorageEnviromentName;

	Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = [&updater, &dbPath]() {
		Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = Lmdb::ReadWriteEnvironment::open(dbPath, maxNamedDatabases, updater);

		if (envResult.isError())
		{
			switch (envResult.getError())
			{
			case Lmdb::ReturnCode::Corrupted:
			case Lmdb::ReturnCode::InvalidFile:
			case Lmdb::ReturnCode::Panic:
			case Lmdb::ReturnCode::Problem:
				// on fatal problems just recreate the DB
				std::filesystem::remove_all(dbPath);
				return Lmdb::ReadWriteEnvironment::open(dbPath, maxNamedDatabases, updater);
				break;
			default:
				break;
			}
		}

		return envResult;
	}();

	// ToDo: on non-fatal problems wait and try again

	if (envResult.isError())
	{
		return std::nullopt;
	}

	return ServerConfigStorage(envResult.consumeResult());
}

std::optional<ServerConfigStorage::ConnectionIdx> ServerConfigStorage::addConfirmedClientBinding(ClientBinding&& binding) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError())
	{
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadWriteCursor> cursor = Lmdb::ReadWriteCursor::open(wrapper->transaction, wrapper->database);
	if (cursor.isError())
	{
		return std::nullopt;
	}

	// find if we have a client name collision
	std::string resolvedClientName = std::move(binding.clientName);
	ConnectionIdx lastOccupiedIndex = std::numeric_limits<ConnectionIdx>::max();
	ConnectionIdx firstFreeIndex = std::numeric_limits<ConnectionIdx>::max();
	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		std::string tempProcessedClientName;
		bool hadConflict = false;
		std::vector<uint32_t> sortedConflictingNumbers;
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() < sizeof(ConnectionIdx))
			{
				reportDebugError("Unexpected key size {}", view->key.size());
				continue;
			}

			// the keys are sorted asc (big endian serialization => lexicographical byte sorting)
			const ConnectionIdx currentIndex = Serialization::readUint32(view->key);
			if (firstFreeIndex == std::numeric_limits<ConnectionIdx>::max() && lastOccupiedIndex != std::numeric_limits<ConnectionIdx>::max() && currentIndex > lastOccupiedIndex + 1)
			{
				firstFreeIndex = lastOccupiedIndex + 1;
			}
			lastOccupiedIndex = currentIndex;

			if (view->value.size() > 1)
			{
				Serialization::GenericDeserializationWrapper deserializer{ view->value };
				if (!deserializer.readShortString(tempProcessedClientName, "clientName"))
				{
					reportDebugError("Could not read client name from the database");
					return std::nullopt;
				}

				if (tempProcessedClientName.starts_with(resolvedClientName))
				{
					if (tempProcessedClientName.size() == resolvedClientName.size())
					{
						// same string, needs resolution
						hadConflict = true;
					}
					else
					{
						// check if the reminder is "_[number]", and in that case record
						if (tempProcessedClientName.size() > resolvedClientName.size()
							&& tempProcessedClientName.size() <= resolvedClientName.size() + 9
							&& tempProcessedClientName[resolvedClientName.size()] == '_')
						{
							uint32_t digits = 0;
							for (size_t i = resolvedClientName.size() + 1; i < tempProcessedClientName.size(); ++i)
							{
								const char c = tempProcessedClientName[i];
								if (c >= '0' && c <= '9')
								{
									digits = digits * 10 + (c - '0');
								}
								else
								{
									break;
								}
							}

							if (digits > 0)
							{
								sortedConflictingNumbers.insert(
									std::lower_bound(sortedConflictingNumbers.begin(), sortedConflictingNumbers.end(), digits),
									digits
								);
							}
						}
					}
				}
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}

		if (hadConflict)
		{
			// find first gap
			uint32_t firstFreeNumber = static_cast<uint32_t>(sortedConflictingNumbers.size()) + 1;
			for (size_t i = 0; i < sortedConflictingNumbers.size(); ++i)
			{
				if (sortedConflictingNumbers[i] != i + 1)
				{
					firstFreeNumber = static_cast<uint32_t>(i + 1);
					break;
				}
			}
			resolvedClientName += '_' + std::to_string(firstFreeNumber);
		}
	}
	else if (returnCode == Lmdb::ReturnCode::NotFound)
	{
		// no records, assign free index
		firstFreeIndex = 0;
	}
	else
	{
		return std::nullopt;
	}

	if (firstFreeIndex == std::numeric_limits<ConnectionIdx>::max())
	{
		if (lastOccupiedIndex != std::numeric_limits<ConnectionIdx>::max())
		{
			firstFreeIndex = lastOccupiedIndex + 1;
		}
		else
		{
			reportDebugError("Could not find a free index, possibly a logical error");
			return std::nullopt;
		}
	}

	std::vector<std::byte> value;
	value.resize(
		1
		+ resolvedClientName.size()
		+ binding.nsdIdentificationHash.size()
		+ binding.nsdEncryptionKey.size()
		+ binding.encryptedRequestIdentificationHash.size()
		+ binding.remoteStaticKey.size()
		+ Cryptography::HybridPublicKeySize
		+ Cryptography::HybridSecretKeySize
	);
	Serialization::GenericSerializationWrapper serializer{ value };

	if (!serializer.writeShortString(resolvedClientName, "clientName")) { return std::nullopt; }
	if (!serializer.writeFixedData(binding.nsdIdentificationHash, "nsdIdentificationHash")) { return std::nullopt; }
	if (!serializer.writeFixedData(binding.nsdEncryptionKey, "nsdEncryptionKey")) { return std::nullopt; }
	if (!serializer.writeFixedData(binding.encryptedRequestIdentificationHash, "encryptedRequestIdentificationHash")) { return std::nullopt; }
	const Cryptography::HybridPublicKey publicKey = binding.staticKeys.publicKey();
	const Cryptography::HybridSecretKey secretKey = binding.staticKeys.secretKey();
	if (!serializer.writeFixedData(binding.remoteStaticKey, "remoteStaticKey")) { return std::nullopt; }
	if (!serializer.writeFixedData(publicKey, "publicKey")) { return std::nullopt; }
	if (!serializer.writeFixedData(secretKey, "secretKey")) { return std::nullopt; }
	assertFatalRelease(serializer.getBytesWritten() == value.size(), "Logical error, serialization of confirmed binding leaves not filled bytes, buffer size: {} written: {}", value.size(), serializer.getBytesWritten());

	std::array<std::byte, 4> key;
	Serialization::writeUint32(key, firstFreeIndex);
	returnCode = wrapper->database.put(key, value);
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return std::nullopt;
	}

	if (!ServerStorageInternal::incrementClientBindingVersion(wrapper->transaction)) [[unlikely]]
	{
		return std::nullopt;
	}

	returnCode = wrapper->commitTransaction(std::move(*cursor));
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return std::nullopt;
	}

	return firstFreeIndex;
}

bool ServerConfigStorage::removeConfirmedClientBinding(const ConnectionIdx connectionIdx) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteTransaction> transaction = Lmdb::ReadWriteTransaction::create(mEnvironment);
	if (transaction.isError()) [[unlikely]]
	{
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> confirmedDb = Lmdb::ReadWriteDatabase::open(*transaction, ServerStorageInternal::ConfirmedDatabaseName);
	if (confirmedDb.isValid()) [[likely]]
	{
		std::array<std::byte, 4> key;
		Serialization::writeUint32(key, connectionIdx);
		[[maybe_unused]] const Lmdb::ReturnCode returnCode = confirmedDb->deleteKey(key);
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> identificationTagsDb = Lmdb::ReadWriteDatabase::open(*transaction, ServerStorageInternal::IdentificationTagIndicesDatabaseName);
	if (identificationTagsDb.isValid()) [[likely]]
	{
		std::array<std::byte, 5> key;

		Serialization::writeUint32(std::span(key).subspan(0, 4), connectionIdx);
		key[4] = static_cast<std::byte>(ServerConfigStorage::IdentificationTagType::Nsd);

		[[maybe_unused]] Lmdb::ReturnCode returnCode1 = identificationTagsDb->deleteKey(key);

		Serialization::writeUint32(std::span(key).subspan(0, 4), connectionIdx);
		key[4] = static_cast<std::byte>(ServerConfigStorage::IdentificationTagType::EncryptedRequest);
		[[maybe_unused]] Lmdb::ReturnCode returnCode2 = identificationTagsDb->deleteKey(key);
	}

	if (!ServerStorageInternal::incrementClientBindingVersion(*transaction)) [[unlikely]]
	{
		return false;
	}

	const Lmdb::ReturnCode returnCode = Lmdb::commitTransactionNoCursors(std::move(*transaction));
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return false;
	}

	return true;
}

std::optional<ServerConfigStorage::ClientBinding> ServerConfigStorage::getConfirmedClientBinding(const ConnectionIdx connectionIdx) noexcept
{
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError())
	{
		return std::nullopt;
	}

	std::array<std::byte, 4> key;
	Serialization::writeUint32(key, connectionIdx);
	std::vector<std::byte> value;
	Lmdb::ReturnCode returnCode = wrapper->database.getDynamic(key, value);
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return std::nullopt;
	}

	ClientBinding result{};
	Serialization::GenericDeserializationWrapper deserializer{ value };

	if (!deserializer.readShortString(result.clientName, "clientName")) { return std::nullopt; }
	if (!deserializer.readFixedData(result.nsdIdentificationHash, "nsdIdentificationHash")) { return std::nullopt; }
	if (!deserializer.readFixedData(result.nsdEncryptionKey, "nsdEncryptionKey")) { return std::nullopt; }
	if (!deserializer.readFixedData(result.encryptedRequestIdentificationHash, "encryptedRequestIdentificationHash")) { return std::nullopt; }
	Cryptography::HybridPublicKey publicKey;
	Cryptography::HybridSecretKey secretKey;
	if (!deserializer.readFixedData(result.remoteStaticKey, "remoteStaticKey")) { return std::nullopt; }
	if (!deserializer.readFixedData(publicKey, "publicKey")) { return std::nullopt; }
	if (!deserializer.readFixedData(secretKey, "secretKey")) { return std::nullopt; }
	Cryptography::HybridPublicKeyParts publicKeyParts = Cryptography::splitHybridPublicKey(publicKey);
	Cryptography::HybridSecretKeyParts secretKeyParts = Cryptography::splitHybridSecretKey(secretKey);
	result.staticKeys.x25519.publicKey = std::move(publicKeyParts.x25519);
	result.staticKeys.kem.publicKey = std::move(publicKeyParts.kem);
	result.staticKeys.x25519.secretKey = std::move(secretKeyParts.x25519);
	result.staticKeys.kem.secretKey = std::move(secretKeyParts.kem);

	if (deserializer.getBytesRead() != value.size())
	{
		reportReleaseError("Deserialization of server binding read incorrect number of bytes: got {}, read {}", value.size(), deserializer.getBytesRead());
		return std::nullopt;
	}

	return result;
}

std::vector<ServerConfigStorage::ConfirmedClientListItem> ServerConfigStorage::getAllConfirmedClients() noexcept
{
	std::vector<ServerConfigStorage::ConfirmedClientListItem> result;
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return result;
	}

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(wrapper->transaction, wrapper->database);
	if (cursor.isError())
	{
		return result;
	}

	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() == sizeof(ConnectionIdx))
			{
				result.emplace_back();
				result.back().connectionIdx = Serialization::readUint32(view->key);
				if (view->value.size() > 2)
				{
					Serialization::GenericDeserializationWrapper deserializer{ view->value };
					deserializer.readShortString(result.back().clientName, "clientName");
				}
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}

	return result;
}

bool ServerConfigStorage::hasConfirmedClientBinding(const ConnectionIdx connectionIdx) noexcept
{
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError())
	{
		return false;
	}

	std::array<std::byte, 4> key;
	Serialization::writeUint32(key, connectionIdx);
	bool isFound = false;
	Lmdb::ReturnCode returnCode = wrapper->database.readValue(key, [&isFound](std::span<const std::byte>) {
		isFound = true;
	});
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return false;
	}
	return isFound;
}

void ServerConfigStorage::updateNsdIdentificationHashes(std::vector<Cryptography::HashResult>& inOutHashes, std::vector<Cryptography::CipherKey>& inOutEncryptionKeys, std::vector<ConnectionIdx>& inOutIds, size_t& outNumAdded, std::vector<size_t>& inOutIdicesToRemove, std::optional<uint32_t>& inOutLastReadVersion) noexcept
{
	assertFatalRelease(inOutHashes.size() == inOutEncryptionKeys.size(), "Logical error: nsd hashes size desynced with encryption keys, this should never happen");

	outNumAdded = 0;
	const std::optional<uint32_t> lastKnownVersion = inOutLastReadVersion;
	inOutLastReadVersion = std::nullopt;

	Lmdb::Result<Lmdb::ReadOnlyTransaction> transactionResult = Lmdb::ReadOnlyTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return;
	}
	Lmdb::ReadOnlyTransaction transaction = transactionResult.consumeResult();

	const std::optional<uint32_t> readVersion = ServerStorageInternal::readClientBindingVersion(transaction);

	if (lastKnownVersion.has_value() && readVersion.has_value() && *readVersion == *lastKnownVersion)
	{
		// bindings haven't changed since the last scan, nothing to add or remove
		inOutLastReadVersion = readVersion;
		return;
	}

	bool scanCompleted = true;

	Lmdb::Result<Lmdb::ReadOnlyDatabase> databaseResult = Lmdb::ReadOnlyDatabase::open(transaction, ServerStorageInternal::ConfirmedDatabaseName);
	if (databaseResult.isError())
	{
		return;
	}
	Lmdb::ReadOnlyDatabase database = databaseResult.consumeResult();

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(transaction, database);
	if (cursor.isError())
	{
		return;
	}

	std::vector<uint32_t> existingKeys;
	const size_t initialSize = inOutHashes.size();

	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() == sizeof(ConnectionIdx)) [[likely]]
			{
				// the keys are sorted asc (big endian serialization => lexicographical byte sorting)
				const ConnectionIdx currentIndex = Serialization::readUint32(view->key);
				existingKeys.push_back(currentIndex);

				if (std::find(inOutIds.begin(), inOutIds.end(), currentIndex) == inOutIds.end())
				{
					inOutHashes.emplace_back();
					inOutEncryptionKeys.emplace_back();
					inOutIds.push_back(currentIndex);

					Serialization::GenericDeserializationWrapper deserializer{ view->value };

					if (!deserializer.skipShortString("clientName"))
					{
						inOutHashes.pop_back();
						inOutEncryptionKeys.pop_back();
						inOutIds.pop_back();
						scanCompleted = false;
						break;
					}
					if (!deserializer.readFixedData(inOutHashes.back(), "nsdIdentificationHash"))
					{
						inOutHashes.pop_back();
						inOutEncryptionKeys.pop_back();
						inOutIds.pop_back();
						scanCompleted = false;
						break;
					}
					if (!deserializer.readFixedData(inOutEncryptionKeys.back(), "nsdEncryptionKey"))
					{
						inOutHashes.pop_back();
						inOutEncryptionKeys.pop_back();
						inOutIds.pop_back();
						scanCompleted = false;
						break;
					}

					++outNumAdded;
				}
			}
			else
			{
				reportDebugError("Unexpected key size {}", view->key.size());
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}

	for (size_t i = 0; i < initialSize; ++i)
	{
		if (std::find(existingKeys.begin(), existingKeys.end(), inOutIds[i]) == existingKeys.end())
		{
			if (std::find(inOutIdicesToRemove.begin(), inOutIdicesToRemove.end(), inOutIds[i]) == inOutIdicesToRemove.end())
			{
				inOutIdicesToRemove.push_back(i);
			}
		}
	}

	if (scanCompleted)
	{
		inOutLastReadVersion = readVersion;
	}
}

void ServerConfigStorage::updateEncryptedRequestsIdentificationHashes(std::vector<Cryptography::HashResult>& inOutHashes, std::vector<ConnectionIdx>& inOutIds, size_t& outNumAdded, std::vector<size_t>& inOutIdicesToRemove, std::optional<uint32_t>& inOutLastReadVersion) noexcept
{
	outNumAdded = 0;
	const std::optional<uint32_t> lastKnownVersion = inOutLastReadVersion;
	inOutLastReadVersion = std::nullopt;

	Lmdb::Result<Lmdb::ReadOnlyTransaction> transactionResult = Lmdb::ReadOnlyTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return;
	}
	Lmdb::ReadOnlyTransaction transaction = transactionResult.consumeResult();

	const std::optional<uint32_t> readVersion = ServerStorageInternal::readClientBindingVersion(transaction);

	if (lastKnownVersion.has_value() && readVersion.has_value() && *readVersion == *lastKnownVersion)
	{
		// bindings haven't changed since the last scan, nothing to add or remove
		inOutLastReadVersion = readVersion;
		return;
	}

	bool scanCompleted = true;

	Lmdb::Result<Lmdb::ReadOnlyDatabase> databaseResult = Lmdb::ReadOnlyDatabase::open(transaction, ServerStorageInternal::ConfirmedDatabaseName);
	if (databaseResult.isError())
	{
		return;
	}
	Lmdb::ReadOnlyDatabase database = databaseResult.consumeResult();

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(transaction, database);
	if (cursor.isError())
	{
		return;
	}

	std::vector<uint32_t> existingKeys;
	const size_t initialSize = inOutHashes.size();

	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() == sizeof(ConnectionIdx)) [[likely]]
			{
				// the keys are sorted asc (big endian serialization => lexicographical byte sorting)
				const ConnectionIdx currentIndex = Serialization::readUint32(view->key);
				existingKeys.push_back(currentIndex);

				if (std::find(inOutIds.begin(), inOutIds.end(), currentIndex) == inOutIds.end())
				{
					inOutHashes.emplace_back();
					inOutIds.push_back(currentIndex);

					Serialization::GenericDeserializationWrapper deserializer{ view->value };

					if (!deserializer.skipShortString("clientName"))
					{
						inOutHashes.pop_back();
						inOutIds.pop_back();
						scanCompleted = false;
						break;
					}
					if (!deserializer.skipBytes(Cryptography::HASHLEN))
					{
						inOutHashes.pop_back();
						inOutIds.pop_back();
						scanCompleted = false;
						break;
					}
					if (!deserializer.skipBytes(Cryptography::CipherKeySize))
					{
						inOutHashes.pop_back();
						inOutIds.pop_back();
						scanCompleted = false;
						break;
					}
					if (!deserializer.readFixedData(inOutHashes.back(), "encryptedRequestIdentificationHash"))
					{
						inOutHashes.pop_back();
						inOutIds.pop_back();
						scanCompleted = false;
						break;
					}

					++outNumAdded;
				}
			}
			else
			{
				reportDebugError("Unexpected key size {}", view->key.size());
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}

	for (size_t i = 0; i < initialSize; ++i)
	{
		if (std::find(existingKeys.begin(), existingKeys.end(), inOutIds[i]) == existingKeys.end())
		{
			if (std::find(inOutIdicesToRemove.begin(), inOutIdicesToRemove.end(), inOutIds[i]) == inOutIdicesToRemove.end())
			{
				inOutIdicesToRemove.push_back(i);
			}
		}
	}

	if (scanCompleted)
	{
		inOutLastReadVersion = readVersion;
	}
}

[[nodiscard]] std::optional<std::array<uint32_t, 3>> ServerConfigStorage::getFirstIdentificationKeyIndexesInPeriods(ConnectionIdx connectionIdx, ServerConfigStorage::IdentificationTagType tagType, uint32_t currentPeriodIndex) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::IdentificationTagIndicesDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return std::nullopt;
	}

	std::array<std::byte, 5> key;
	Serialization::writeUint32(std::span(key).subspan(0, 4), connectionIdx);
	key[4] = static_cast<std::byte>(tagType);
	std::array<std::byte, sizeof(uint32_t) + sizeof(uint32_t) * 3> value;
	size_t bytesRead = 0;
	Lmdb::ReturnCode returnCode = wrapper->database.get(key, value, bytesRead);
	if (returnCode != Lmdb::ReturnCode::Success && returnCode != Lmdb::ReturnCode::NotFound)
	{
		return std::nullopt;
	}

	uint32_t lastCurrentPeriod = 0;
	std::array<uint32_t, 3> periodIndices = {};
	if (returnCode != Lmdb::ReturnCode::NotFound)
	{
		if (bytesRead != value.size())
		{
			return std::nullopt;
		}

		Serialization::GenericDeserializationWrapper deserializer{ value };

		if (!deserializer.readUint32(lastCurrentPeriod, "currentPeriod")) { return std::nullopt; }
		if (!deserializer.readUint32(periodIndices[0], "previousPeriodIndex")) { return std::nullopt; }
		if (!deserializer.readUint32(periodIndices[1], "currentPeriodIndex")) { return std::nullopt; }
		if (!deserializer.readUint32(periodIndices[2], "nextPeriodIndex")) { return std::nullopt; }

		if (deserializer.getBytesRead() != value.size()) [[unlikely]]
		{
			reportReleaseError("Deserialization of identification tag indices read incorrect number of bytes: got {}, read {}", value.size(), deserializer.getBytesRead());
			return std::nullopt;
		}

		if (currentPeriodIndex != lastCurrentPeriod)
		{
			if (currentPeriodIndex > lastCurrentPeriod)
			{
				const size_t shiftLeft = (currentPeriodIndex - lastCurrentPeriod);

				if (shiftLeft > 2)
				{
					periodIndices = {};
				}
				else
				{
					std::fill(periodIndices.begin(), periodIndices.begin() + shiftLeft, uint32_t(0));
					std::rotate(periodIndices.begin(), periodIndices.begin() + shiftLeft, periodIndices.end());
				}
			}
			else
			{
				const size_t shiftRight = (lastCurrentPeriod - currentPeriodIndex);

				if (shiftRight > 2)
				{
					periodIndices = {};
				}
				else
				{
					std::fill(periodIndices.begin() + (periodIndices.size() - shiftRight), periodIndices.end(), uint32_t(0));
					std::rotate(periodIndices.begin(), periodIndices.begin() + (periodIndices.size() - shiftRight), periodIndices.end());
				}
			}
		}
	}

	if (returnCode == Lmdb::ReturnCode::NotFound || currentPeriodIndex != lastCurrentPeriod)
	{
		Serialization::GenericSerializationWrapper serializer{ value };

		if (!serializer.writeUint32(currentPeriodIndex, "currentPeriod")) { return std::nullopt; }
		if (!serializer.writeUint32(periodIndices[0], "previousPeriodIndex")) { return std::nullopt; }
		if (!serializer.writeUint32(periodIndices[1], "currentPeriodIndex")) { return std::nullopt; }
		if (!serializer.writeUint32(periodIndices[2], "nextPeriodIndex")) { return std::nullopt; }
		assertFatalRelease(serializer.getBytesWritten() == value.size(), "Logical error, serialization of confirmed binding leaves not filled bytes, buffer size: {} written: {}", value.size(), serializer.getBytesWritten());

		returnCode = wrapper->database.put(key, value);
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return std::nullopt;
		}

		returnCode = wrapper->commitTransactionNoCursors();
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return std::nullopt;
		}
	}

	return periodIndices;
}

void ServerConfigStorage::consumeIdentificationKeyIndexesInPeriod(ConnectionIdx connectionIdx, ServerConfigStorage::IdentificationTagType tagType, uint32_t periodIndex, uint32_t lastIndexInPeriodToConsume) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::IdentificationTagIndicesDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return;
	}

	std::array<std::byte, 5> key;
	Serialization::writeUint32(std::span(key).subspan(0, 4), connectionIdx);
	key[4] = static_cast<std::byte>(tagType);
	std::array<std::byte, sizeof(uint32_t) + sizeof(uint32_t) * 3> value;
	size_t bytesRead = 0;
	Lmdb::ReturnCode returnCode = wrapper->database.get(key, value, bytesRead);
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return;
	}

	if (bytesRead != value.size())
	{
		return;
	}

	Serialization::GenericDeserializationWrapper deserializer{ value };

	uint32_t recordedCurrentPeriod = 0;
	std::array<uint32_t, 3> periodIndices = {};

	if (!deserializer.readUint32(recordedCurrentPeriod, "currentPeriod")) { return; }
	if (!deserializer.readUint32(periodIndices[0], "previousPeriodIndex")) { return; }
	if (!deserializer.readUint32(periodIndices[1], "currentPeriodIndex")) { return; }
	if (!deserializer.readUint32(periodIndices[2], "nextPeriodIndex")) { return; }

	if (deserializer.getBytesRead() != value.size()) [[unlikely]]
	{
		reportReleaseError("Deserialization of identification tag indices read incorrect number of bytes: got {}, read {}", value.size(), deserializer.getBytesRead());
		return;
	}

	// if we are trying to consume a tag from a period we don't know about, skip it
	if ((periodIndex > recordedCurrentPeriod && periodIndex - recordedCurrentPeriod > 1)
		|| (periodIndex < recordedCurrentPeriod && recordedCurrentPeriod - periodIndex > 1)) [[unlikely]]
	{
		reportReleaseError("We tried to consume a tag from a period that is too old or too new last={} new={}", recordedCurrentPeriod, periodIndex);
		return;
	}

	if (periodIndex < recordedCurrentPeriod)
	{
		Serialization::writeUint32(std::span(value).subspan(sizeof(uint32_t) * 1, sizeof(uint32_t)), std::max(periodIndices[0], lastIndexInPeriodToConsume + 1));
	}
	else if (periodIndex == recordedCurrentPeriod)
	{
		Serialization::writeUint32(std::span(value).subspan(sizeof(uint32_t) * 2, sizeof(uint32_t)), std::max(periodIndices[1], lastIndexInPeriodToConsume + 1));
	}
	else
	{
		Serialization::writeUint32(std::span(value).subspan(sizeof(uint32_t) * 3, sizeof(uint32_t)), std::max(periodIndices[2], lastIndexInPeriodToConsume + 1));
	}

	returnCode = wrapper->database.put(key, value);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return;
	}

	returnCode = wrapper->commitTransactionNoCursors();
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return;
	}
}

std::optional<std::array<std::byte, 16>> ServerConfigStorage::getOrGenerateServerId() noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::ConfigDatabaseName);
	if (wrapper.isError())
	{
		return std::nullopt;
	}

	std::array<std::byte, 16> result;
	size_t readBytes = 0;
	Lmdb::ReturnCode returnCode = wrapper->database.get(std::as_bytes(std::span<const char>(ServerStorageInternal::ServerIdKey)), result, readBytes);

	if (returnCode == Lmdb::ReturnCode::NotFound)
	{
		Cryptography::fillWithRandomBytes(result);
		returnCode = wrapper->database.put(std::as_bytes(std::span<const char>(ServerStorageInternal::ServerIdKey)), result);
		if (returnCode != Lmdb::ReturnCode::Success)
		{
			return std::nullopt;
		}

		returnCode = wrapper->commitTransactionNoCursors();
		if (returnCode != Lmdb::ReturnCode::Success)
		{
			return std::nullopt;
		}
	}
	else if (returnCode != Lmdb::ReturnCode::Success)
	{
		return std::nullopt;
	}
	return result;
}

ServerConfigStorage::ServerConfigStorage(Lmdb::ReadWriteEnvironment&& environment) noexcept
	: mEnvironment(std::move(environment))
{
}
