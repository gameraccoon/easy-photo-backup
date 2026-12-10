// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/primitives/hybrid_kem_functions.h"

TEST(CryptographyHybridKemFunctions, splitPublicAndSecretKeys_matchesGeneratedParts)
{
	const Cryptography::HybridKeypair keypair = Cryptography::generateKeypair_hybrid();

	const Cryptography::HybridPublicKeyParts publicKeyParts = Cryptography::splitHybridPublicKey(keypair.publicKey());
	EXPECT_EQ(publicKeyParts.x25519, keypair.x25519.publicKey);
	EXPECT_EQ(publicKeyParts.kem, keypair.kem.publicKey);

	const Cryptography::HybridSecretKeyParts secretKeyParts = Cryptography::splitHybridSecretKey(keypair.secretKey());
	EXPECT_EQ(secretKeyParts.x25519, keypair.x25519.secretKey);
	EXPECT_EQ(secretKeyParts.kem, keypair.kem.secretKey);
}

TEST(CryptographyHybridKemFunctions, publicKey_storesMlKemFirst)
{
	const Cryptography::HybridKeypair keypair = Cryptography::generateKeypair_hybrid();
	const Cryptography::HybridPublicKey publicKey = keypair.publicKey();

	EXPECT_TRUE(std::equal(keypair.kem.publicKey.raw.begin(), keypair.kem.publicKey.raw.end(), publicKey.raw.begin()));
	EXPECT_TRUE(std::equal(keypair.x25519.publicKey.raw.begin(), keypair.x25519.publicKey.raw.end(), publicKey.raw.begin() + Cryptography::MlKem768PublicKeySize));
}

TEST(CryptographyHybridKemFunctions, secretKey_storesMlKemFirst)
{
	const Cryptography::HybridKeypair keypair = Cryptography::generateKeypair_hybrid();
	const Cryptography::HybridSecretKey secretKey = keypair.secretKey();

	EXPECT_TRUE(std::equal(keypair.kem.secretKey.raw.begin(), keypair.kem.secretKey.raw.end(), secretKey.raw.begin()));
	EXPECT_TRUE(std::equal(keypair.x25519.secretKey.raw.begin(), keypair.x25519.secretKey.raw.end(), secretKey.raw.begin() + Cryptography::MlKem768SecretKeySize));
}
