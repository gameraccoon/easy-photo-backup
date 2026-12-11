// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/cryptography/primitives/kem_functions.h"

#include <cstddef>
#include <cstdint>
#include <span>

#include <mlkem_native.h>

#include "common_shared/cryptography/utils/random.h"
#include "common_shared/debug/assert.h"

static_assert(Cryptography::MlKem768PublicKeySize == MLKEM768_PUBLICKEYBYTES, "ML-KEM-768 public key size mismatch");
static_assert(Cryptography::MlKem768SecretKeySize == MLKEM768_SECRETKEYBYTES, "ML-KEM-768 secret key size mismatch");
static_assert(Cryptography::MlKem768CiphertextSize == MLKEM768_CIPHERTEXTBYTES, "ML-KEM-768 ciphertext size mismatch");
static_assert(Cryptography::KemSharedSecretSize == MLKEM_BYTES, "ML-KEM shared secret size mismatch");

// global implementation used by mlkem-native library (referenced in CMakeLists.txt)
extern "C" int EasyPhotoBackupMlKem768_randombytes(uint8_t* out, size_t outlen)
{
	Cryptography::fillWithRandomBytes(std::span<std::byte>(reinterpret_cast<std::byte*>(out), outlen));
	return 0;
}

namespace Cryptography
{
	KemKeypair generateKeypair_mlkem768() noexcept
	{
		KemKeypair newKeypair;

		const int status = EasyPhotoBackupMlKem768_keypair(
			reinterpret_cast<uint8_t*>(newKeypair.publicKey.raw.data()),
			reinterpret_cast<uint8_t*>(newKeypair.secretKey.raw.data())
		);
		assertFatalRelease(status == 0, "ML-KEM-768 keypair generation failed with error {}", status);

		return newKeypair;
	}

	std::optional<KemEncapsResult> encapsulate_mlkem768(const KemPublicKey& publicKey) noexcept
	{
		KemEncapsResult result;

		const int status = EasyPhotoBackupMlKem768_enc(
			reinterpret_cast<uint8_t*>(result.ciphertext.raw.data()),
			reinterpret_cast<uint8_t*>(result.sharedSecret.raw.data()),
			reinterpret_cast<const uint8_t*>(publicKey.raw.data())
		);
		if (status != 0)
		{
			return std::nullopt;
		}

		return result;
	}

	std::optional<KemSharedSecret> decapsulate_mlkem768(const KemSecretKey& secretKey, const KemCiphertext& ciphertext) noexcept
	{
		KemSharedSecret sharedSecret;

		const int status = EasyPhotoBackupMlKem768_dec(
			reinterpret_cast<uint8_t*>(sharedSecret.raw.data()),
			reinterpret_cast<const uint8_t*>(ciphertext.raw.data()),
			reinterpret_cast<const uint8_t*>(secretKey.raw.data())
		);
		if (status != 0)
		{
			return std::nullopt;
		}

		return sharedSecret;
	}
} // namespace Cryptography
