// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/cryptography/types/kem_types.h"
#include "common_shared/cryptography/types/x25519_types.h"

namespace Cryptography
{
	// hybrid public and secret keys concatenate the ML-KEM-768 and X25519 (ML-KEM-768 first)
	constexpr std::size_t HybridPublicKeySize = MlKem768PublicKeySize + X25519KeySize;
	constexpr std::size_t HybridSecretKeySize = MlKem768SecretKeySize + X25519KeySize;

	using HybridPublicKey = ByteSequence<ByteSequenceTag::HybridPublicKey, HybridPublicKeySize>;
	using HybridSecretKey = ByteSequence<ByteSequenceTag::HybridSecretKey, HybridSecretKeySize>;

	struct HybridPublicKeyParts
	{
		X25519PublicKey x25519;
		KemPublicKey kem;
	};

	struct HybridSecretKeyParts
	{
		X25519SecretKey x25519;
		KemSecretKey kem;
	};

	struct HybridKeypair
	{
		X25519Keypair x25519;
		KemKeypair kem;

		[[nodiscard]] HybridKeypair clone() const noexcept
		{
			return HybridKeypair{
				.x25519 = x25519.clone(),
				.kem = kem.clone(),
			};
		}

		[[nodiscard]] HybridPublicKey publicKey() const noexcept;
		[[nodiscard]] HybridSecretKey secretKey() const noexcept;
	};

	[[nodiscard]] HybridPublicKeyParts splitHybridPublicKey(const HybridPublicKey& publicKey) noexcept;
	[[nodiscard]] HybridSecretKeyParts splitHybridSecretKey(const HybridSecretKey& secretKey) noexcept;
} // namespace Cryptography
