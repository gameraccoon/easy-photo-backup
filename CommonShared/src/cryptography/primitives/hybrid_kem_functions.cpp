// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/cryptography/primitives/hybrid_kem_functions.h"

#include <algorithm>

#include "common_shared/cryptography/primitives/kem_functions.h"
#include "common_shared/cryptography/primitives/x25519_functions.h"

namespace Cryptography
{
	HybridPublicKey HybridKeypair::publicKey() const noexcept
	{
		HybridPublicKey result;
		std::copy(kem.publicKey.raw.begin(), kem.publicKey.raw.end(), result.raw.begin());
		std::copy(x25519.publicKey.raw.begin(), x25519.publicKey.raw.end(), result.raw.begin() + MlKem768PublicKeySize);
		return result;
	}

	HybridSecretKey HybridKeypair::secretKey() const noexcept
	{
		HybridSecretKey result;
		std::copy(kem.secretKey.raw.begin(), kem.secretKey.raw.end(), result.raw.begin());
		std::copy(x25519.secretKey.raw.begin(), x25519.secretKey.raw.end(), result.raw.begin() + MlKem768SecretKeySize);
		return result;
	}

	HybridPublicKeyParts splitHybridPublicKey(const HybridPublicKey& publicKey) noexcept
	{
		HybridPublicKeyParts result;
		std::copy_n(publicKey.raw.begin(), MlKem768PublicKeySize, result.kem.raw.begin());
		std::copy_n(publicKey.raw.begin() + MlKem768PublicKeySize, X25519KeySize, result.x25519.raw.begin());
		return result;
	}

	HybridSecretKeyParts splitHybridSecretKey(const HybridSecretKey& secretKey) noexcept
	{
		HybridSecretKeyParts result;
		std::copy_n(secretKey.raw.begin(), MlKem768SecretKeySize, result.kem.raw.begin());
		std::copy_n(secretKey.raw.begin() + MlKem768SecretKeySize, X25519KeySize, result.x25519.raw.begin());
		return result;
	}

	HybridKeypair generateKeypair_hybrid() noexcept
	{
		return HybridKeypair{
			.x25519 = generateKeypair_x25519(),
			.kem = generateKeypair_mlkem768(),
		};
	}
} // namespace Cryptography
