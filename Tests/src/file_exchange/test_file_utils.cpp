// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <gtest/gtest.h>

#include "common_shared/files/file_utils.h"

TEST(FileUtils, isFilePathAcceptable_test)
{
	EXPECT_TRUE(Files::isFilePathAcceptable("file.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("no_ext"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file.jpg"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file.jpeg"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file.exe"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file.two.extensions"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file name with spaces"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file..name..with..dots"));
	EXPECT_TRUE(Files::isFilePathAcceptable("dir/file.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("folder\\file.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("dir//file.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("long/long/path/to/a/file/consisting/of/many/subdirectories.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("path/with spaces.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable(""));
	EXPECT_FALSE(Files::isFilePathAcceptable("../file_escaping_root.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("./file_with_extra_spec.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("./../file.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("test/../file.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("test/./file.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("/global//path.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("/file /with_root_in_the_middle.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("file_ending_with_slash/"));
}

TEST(FileUtils, PathWithPlatformSpecificRootSyntax_CheckFilePath_HandledPerPlatformRules)
{
#if defined(_WIN32) || defined(_WIN64)
	EXPECT_TRUE(Files::isFilePathAcceptable("dir\\separated_by_backslash"));
	EXPECT_FALSE(Files::isFilePathAcceptable("\\file_with_root_directory.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("file:with:colons.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("C:file_with_drive_relative_path.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("C:dir/file.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("C:dir\\file.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("D:/another/global/path.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("C:"));
	EXPECT_FALSE(Files::isFilePathAcceptable("file_ending_with_space.txt "));
	EXPECT_FALSE(Files::isFilePathAcceptable("folder_ending_with_space /file.txt"));
	EXPECT_FALSE(Files::isFilePathAcceptable("folder_ending_with_space \\file.txt"));
#else
	// some of these cases may as well be prohibited, but I leave them in case someone genuinly wants them to work
	EXPECT_TRUE(Files::isFilePathAcceptable("file\\with_backslash_in_name"));
	EXPECT_TRUE(Files::isFilePathAcceptable("\\file_with_backslash_in_name.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file:with:colons.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("C:file_with_colons"));
	EXPECT_TRUE(Files::isFilePathAcceptable("C:dir/file.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("C:dir\\file.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("D:/another/weird/but/acceptable/path.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("C:"));
	EXPECT_TRUE(Files::isFilePathAcceptable("file_ending_with_space.txt "));
	EXPECT_TRUE(Files::isFilePathAcceptable("folder_ending_with_space /file.txt"));
	EXPECT_TRUE(Files::isFilePathAcceptable("space_in_the_middle_of_a \\file.txt"));
#endif
}
