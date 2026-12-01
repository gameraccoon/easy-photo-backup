// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "tests/assert_helper.h"
#include <gtest/gtest.h>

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
		std::vector<std::filesystem::path> files = FileSendHelpers::collectFilesFromDirectory(folderPath);

		std::vector<std::string> result;
		result.reserve(files.size());
		for (const std::filesystem::path& file : files)
		{
			result.push_back(file.lexically_relative(folderPath).generic_string());
		}
		std::sort(result.begin(), result.end());
		return result;
	}
};

TEST_F(FileSendHelpersTest, CollectFilesFromDirectory_NonExistentPath_ReturnsEmpty)
{
	AssertHelper::ScopedAssertDisabler d{};

	EXPECT_TRUE(FileSendHelpers::collectFilesFromDirectory(std::filesystem::path(TEST_DATA_PATH) / "non_existent").empty());
}

TEST_F(FileSendHelpersTest, CollectFilesFromDirectory_EmptyDirectory_ReturnsEmpty)
{
	const std::filesystem::path root = TEST_DATA_PATH;

	EXPECT_TRUE(FileSendHelpers::collectFilesFromDirectory(root).empty());
}

TEST_F(FileSendHelpersTest, CollectFilesFromDirectory_OnlyDirectories_ReturnsEmpty)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	std::filesystem::create_directories(root / "dir1" / "dir2");

	EXPECT_TRUE(FileSendHelpers::collectFilesFromDirectory(root).empty());
}

TEST_F(FileSendHelpersTest, CollectFilesFromDirectory_FilesInNestedDirectories_ReturnsAllFiles)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	createFile(root / "file_a.txt", "a");
	createFile(root / "dir1" / "file_b.txt", "b");
	createFile(root / "dir1" / "dir2" / "file_c.bin", "c");

	EXPECT_EQ(collectRelativeFiles(root), (std::vector<std::string>{ "dir1/dir2/file_c.bin", "dir1/file_b.txt", "file_a.txt" }));
}

TEST_F(FileSendHelpersTest, CollectFilesFromDirectory_MultipleFilesInOneDirectory_ReturnsAllFiles)
{
	const std::filesystem::path root = TEST_DATA_PATH;
	createFile(root / "file_a.txt", "a");
	createFile(root / "file_b.txt", "b");
	createFile(root / "file_c.txt", "c");

	EXPECT_EQ(collectRelativeFiles(root), (std::vector<std::string>{ "file_a.txt", "file_b.txt", "file_c.txt" }));
}
