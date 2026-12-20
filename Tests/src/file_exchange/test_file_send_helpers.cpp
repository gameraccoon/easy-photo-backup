// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "tests/assert_helper.h"
#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/random.h"

#include "client_shared/file_send_helpers.h"

class FileSendHelpersTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_file_send_helpers";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	static void createFile(const std::filesystem::path& path, std::string_view content)
	{
		std::filesystem::create_directories(path.parent_path());
		std::ofstream file(path);
		file.write(content.data(), content.size());
	}

	static std::vector<std::string> collectRelativeFiles(const std::filesystem::path& folderPath)
	{
		std::vector<std::filesystem::path> files;
		FileSendHelpers::collectFilesFromDirectory(folderPath, folderPath, files);

		std::vector<std::string> result;
		result.reserve(files.size());
		for (const std::filesystem::path& file : files)
		{
			result.push_back(file.generic_string());
		}
		std::sort(result.begin(), result.end());
		return result;
	}

	static ClientConfigStorage::ServerBinding makeRandomBinding(std::string serverName)
	{
		ClientConfigStorage::ServerBinding binding;
		binding.serverName = std::move(serverName);
		Cryptography::fillWithRandomBytes(binding.nsdIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.nsdEncryptionKey);
		Cryptography::fillWithRandomBytes(binding.encryptedRequestIdentificationHash);
		Cryptography::fillWithRandomBytes(binding.remoteStaticKey);
		fillHybridKeypairWithRandomBytes(binding.staticKeys);
		return binding;
	}
};

TEST_F(FileSendHelpersTest, NonExistentPath_CollectFilesFromDirectory_ReturnsEmpty)
{
	AssertHelper::ScopedAssertDisabler d{};

	EXPECT_TRUE(collectRelativeFiles(std::filesystem::path(TEST_DATA_PATH) / "non_existent").empty());
}

TEST_F(FileSendHelpersTest, EmptyDirectory_CollectFilesFromDirectory_ReturnsEmpty)
{
	const std::filesystem::path root = TEST_DATA_PATH;

	EXPECT_TRUE(collectRelativeFiles(root).empty());
}

TEST_F(FileSendHelpersTest, OnlyDirectories_CollectFilesFromDirectory_ReturnsEmpty)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	std::filesystem::create_directories(root / "dir1" / "dir2");

	EXPECT_TRUE(collectRelativeFiles(root).empty());
}

TEST_F(FileSendHelpersTest, FilesInNestedDirectories_CollectFilesFromDirectory_ReturnsAllFiles)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	createFile(root / "file_a.txt", "a");
	createFile(root / "dir1" / "file_b.txt", "b");
	createFile(root / "dir1" / "dir2" / "file_c.bin", "c");

	EXPECT_EQ(collectRelativeFiles(root), (std::vector<std::string>{ "dir1/dir2/file_c.bin", "dir1/file_b.txt", "file_a.txt" }));
}

TEST_F(FileSendHelpersTest, MultipleFilesInOneDirectory_CollectFilesFromDirectory_ReturnsAllFiles)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	createFile(root / "file_a.txt", "a");
	createFile(root / "file_b.txt", "b");
	createFile(root / "file_c.txt", "c");

	EXPECT_EQ(collectRelativeFiles(root), (std::vector<std::string>{ "file_a.txt", "file_b.txt", "file_c.txt" }));
}

TEST_F(FileSendHelpersTest, EmptyDirectory_SendDirectory_ReturnsNoError)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	std::filesystem::create_directories(root / "config");
	std::filesystem::create_directories(root / "sent");
	std::optional<ClientSentFilesStorage> sentFilesStorage = ClientSentFilesStorage::openStorage(root / "sent");
	ASSERT_TRUE(sentFilesStorage.has_value());

	ServerConnectionInfo serverInfo;
	Cryptography::fillWithRandomBytes(serverInfo.serverId);

	const std::optional<std::string> result = FileSendHelpers::sendFiles(makeRandomBinding("server"), *sentFilesStorage, serverInfo, {}, root);

	EXPECT_FALSE(result.has_value());

	uint32_t endIdx = 0;
	const std::vector<ClientSentFilesStorage::ActivityJournalRecord> records = sentFilesStorage->getLastActivityJournalRecords(10, endIdx);
	EXPECT_EQ(records.size(), size_t{ 0 });
}

TEST_F(FileSendHelpersTest, TwoServers_CountUnsentFiles_ReturnsExpectedCounts)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	std::filesystem::create_directories(root / "config");
	std::filesystem::create_directories(root / "sent");

	std::optional<ClientConfigStorage> configStorage = ClientConfigStorage::openStorage(root / "config");
	std::optional<ClientSentFilesStorage> sentFilesStorage = ClientSentFilesStorage::openStorage(root / "sent");
	ASSERT_TRUE(configStorage.has_value());
	ASSERT_TRUE(sentFilesStorage.has_value());

	ClientConfigStorage::ServerId id1{};
	ClientConfigStorage::ServerId id2{};
	Cryptography::fillWithRandomBytes(id1);
	Cryptography::fillWithRandomBytes(id2);

	ASSERT_TRUE(configStorage->addConfirmedServerBinding(id1, makeRandomBinding("server one")));
	ASSERT_TRUE(configStorage->addConfirmedServerBinding(id2, makeRandomBinding("server two")));

	const std::optional<ClientConfigStorage::ServerBinding> binding1 = configStorage->getConfirmedServerBinding(id1);
	const std::optional<ClientConfigStorage::ServerBinding> binding2 = configStorage->getConfirmedServerBinding(id2);
	ASSERT_TRUE(binding1.has_value());
	ASSERT_TRUE(binding2.has_value());

	{
		std::vector<std::filesystem::path> sentFiles;
		sentFiles.push_back("sent_to_both.jpg");
		sentFiles.push_back("sent_to_server1_only.jpg");
		ASSERT_TRUE(sentFilesStorage->addSentFiles(binding1->serverIdx, sentFiles, "", 0, {}));
	}
	{
		std::vector<std::filesystem::path> sentFiles;
		sentFiles.push_back("sent_to_both.jpg");
		ASSERT_TRUE(sentFilesStorage->addSentFiles(binding2->serverIdx, sentFiles, "", 0, {}));
	}

	const std::vector<std::filesystem::path> files = {
		"sent_to_both.jpg",
		"sent_to_server1_only.jpg",
		"never_sent.jpg",
	};

	const auto [unsentToAll, unsentToSome] = FileSendHelpers::countUnsentFiles(*configStorage, *sentFilesStorage, files);
	EXPECT_EQ(unsentToAll, size_t(2));
	EXPECT_EQ(unsentToSome, size_t(1));
}
