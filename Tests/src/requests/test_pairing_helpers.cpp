// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "client_shared/pairing_helpers.h"

TEST(PairingHelpers, SampleChainingKey_GenerateShortAuthentificationString_MatchesExpectedCode)
{
	PendingServerBinding binding;
	vectorToArray(hexToBytes("bdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbd"), binding.chainingKey.raw);

	EXPECT_EQ(binding.generateShortAuthentificationString(), "731538");
}
