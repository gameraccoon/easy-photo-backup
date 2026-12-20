// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "client_shared/client_storage.h"
#include "client_shared/server_connection_info.h"

namespace FileSendHelpers
{
	void collectFilesFromDirectory(const std::filesystem::path& folderPath, const std::filesystem::path& commonRoot, std::vector<std::filesystem::path>& inOutFiles) noexcept;
	void addJournalRecordCheckForNewFiles(ClientSentFilesStorage& clientSentFilesStorage) noexcept;
	[[nodiscard]] std::optional<std::string> sendFiles(const ClientConfigStorage::ServerBinding& serverBinding, ClientSentFilesStorage& clientSentFilesStorage, const ServerConnectionInfo& serverInfo, std::vector<std::filesystem::path>&& filePaths, const std::filesystem::path& commonRoot) noexcept;

	// returns two values: files not backed up to all configured servers, and files not backed up to any server
	[[nodiscard]] std::pair<size_t, size_t> countUnsentFiles(ClientConfigStorage& clientConfigStorage, ClientSentFilesStorage& clientSentFilesStorage, const std::vector<std::filesystem::path>& relativeFilePaths) noexcept;
}
