// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <limits>

#include <gtest/gtest.h>

#include "common_shared/storage/lmdb_basic_types.h"

TEST(LmdbBasicTypes, ParseReturnCode_Success_ReturnsSuccess)
{
	EXPECT_EQ(Lmdb::parseReturnCode(0), Lmdb::ReturnCode::Success);
}

TEST(LmdbBasicTypes, ParseReturnCode_KeyExists_ReturnsKeyExists)
{
	// MDB_KEYEXIST
	EXPECT_EQ(Lmdb::parseReturnCode(-30799), Lmdb::ReturnCode::KeyExists);
}

TEST(LmdbBasicTypes, ParseReturnCode_NotFound_ReturnsNotFound)
{
	// MDB_NOTFOUND
	EXPECT_EQ(Lmdb::parseReturnCode(-30798), Lmdb::ReturnCode::NotFound);
}

TEST(LmdbBasicTypes, ParseReturnCode_Problem_ReturnsProblem)
{
	// MDB_PROBLEM
	EXPECT_EQ(Lmdb::parseReturnCode(-30779), Lmdb::ReturnCode::Problem);
}

TEST(LmdbBasicTypes, ParseReturnCode_TransactionPending_ReturnsTransactionPending)
{
	// MDB_TXN_PENDING
	EXPECT_EQ(Lmdb::parseReturnCode(-30775), Lmdb::ReturnCode::TransactionPending);
}

TEST(LmdbBasicTypes, ParseReturnCode_ShortWrite_ReturnsShortWrite)
{
	// MDB_SHORT_WRITE
	EXPECT_EQ(Lmdb::parseReturnCode(-30772), Lmdb::ReturnCode::ShortWrite);
}

TEST(LmdbBasicTypes, ParseReturnCode_UnknownPositiveCode_ReturnsUnknown)
{
	EXPECT_EQ(Lmdb::parseReturnCode(1), Lmdb::ReturnCode::Unknown);
	EXPECT_EQ(Lmdb::parseReturnCode(std::numeric_limits<int>::max()), Lmdb::ReturnCode::Unknown);
}

TEST(LmdbBasicTypes, ParseReturnCode_UnknownNegativeCode_ReturnsUnknown)
{
	EXPECT_EQ(Lmdb::parseReturnCode(-1), Lmdb::ReturnCode::Unknown);
	EXPECT_EQ(Lmdb::parseReturnCode(std::numeric_limits<int>::min()), Lmdb::ReturnCode::Unknown);
}
