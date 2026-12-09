// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <cstddef>
#include <cstring>
#include <optional>

#include <gtest/gtest.h>

#include "common_shared/cryptography/primitives/kem_functions.h"

TEST(CryptographyKemFunctions, MlKem768_encapsulateDecapsulate_sharedSecretMatches)
{
	const Cryptography::KemKeypair keypair = Cryptography::generateKeypair_mlkem768();
	const std::optional<Cryptography::KemEncapsResult> encapsulated = Cryptography::encapsulate_mlkem768(keypair.publicKey);
	ASSERT_TRUE(encapsulated.has_value());

	const std::optional<Cryptography::KemSharedSecret> decapsulated = Cryptography::decapsulate_mlkem768(keypair.secretKey, encapsulated->ciphertext);
	ASSERT_TRUE(decapsulated.has_value());

	EXPECT_EQ(encapsulated->sharedSecret, decapsulated);
}

TEST(CryptographyKemFunctions, MlKem768_decapsulateWithWrongSecretKey_producesDifferentSecret)
{
	const Cryptography::KemKeypair keypair1 = Cryptography::generateKeypair_mlkem768();
	const Cryptography::KemKeypair keypair2 = Cryptography::generateKeypair_mlkem768();

	const std::optional<Cryptography::KemEncapsResult> encapsulated = Cryptography::encapsulate_mlkem768(keypair1.publicKey);
	ASSERT_TRUE(encapsulated.has_value());

	// ML-KEM uses implicit rejection for invalid ciphertexts, so decapsulation succeeds but must not return the sender's shared secret.
	const std::optional<Cryptography::KemSharedSecret> decapsulated = Cryptography::decapsulate_mlkem768(keypair2.secretKey, encapsulated->ciphertext);
	ASSERT_TRUE(decapsulated.has_value());
	EXPECT_NE(encapsulated->sharedSecret, decapsulated);
}

TEST(CryptographyKemFunctions, MlKem768_encapsulateWithInvalidPublicKey_fails)
{
	Cryptography::KemPublicKey invalidPublicKey;
	std::memset(invalidPublicKey.raw.data(), 0xFF, invalidPublicKey.raw.size());

	EXPECT_FALSE(Cryptography::encapsulate_mlkem768(invalidPublicKey).has_value());
}

TEST(CryptographyKemFunctions, MlKem768_decapsulateWithInvalidSecretKey_fails)
{
	const Cryptography::KemKeypair keypair = Cryptography::generateKeypair_mlkem768();
	const std::optional<Cryptography::KemEncapsResult> encapsulated = Cryptography::encapsulate_mlkem768(keypair.publicKey);
	ASSERT_TRUE(encapsulated.has_value());

	Cryptography::KemSecretKey invalidSecretKey = keypair.secretKey.clone();
	// the last 64 bytes are H(ek) || z. Corrupting H(ek) must fail the FIPS 203 secret-key hash check,
	// corrupting dk_PKE would instead trigger implicit rejection during decapsulation.
	invalidSecretKey.raw[invalidSecretKey.raw.size() - 64] ^= std::byte{ 0x01 };

	EXPECT_FALSE(Cryptography::decapsulate_mlkem768(invalidSecretKey, encapsulated->ciphertext).has_value());
}
