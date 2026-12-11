// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/cryptography/utils/erasable_data.h"

namespace Cryptography
{
	constexpr std::size_t MlKem768PublicKeySize = 1184;
	constexpr std::size_t MlKem768SecretKeySize = 2400;
	constexpr std::size_t MlKem768CiphertextSize = 1088;
	constexpr std::size_t KemSharedSecretSize = 32;

	using KemPublicKey = ByteSequence<ByteSequenceTag::KemPublicKey, MlKem768PublicKeySize>;
	using KemSecretKey = ByteSequence<ByteSequenceTag::KemSecretKey, MlKem768SecretKeySize>;
	using KemCiphertext = ByteSequence<ByteSequenceTag::KemCiphertext, MlKem768CiphertextSize>;
	using KemSharedSecret = ByteSequence<ByteSequenceTag::KemSharedSecret, KemSharedSecretSize>;

	struct KemKeypair
	{
		KemPublicKey publicKey;
		KemSecretKey secretKey;

		[[nodiscard]] KemKeypair clone() const noexcept
		{
			return KemKeypair{
				.publicKey = publicKey.clone(),
				.secretKey = secretKey.clone(),
			};
		}
	};

	struct KemEncapsResult
	{
		KemCiphertext ciphertext;
		KemSharedSecret sharedSecret;

		[[nodiscard]] KemEncapsResult clone() const noexcept
		{
			return KemEncapsResult{
				.ciphertext = ciphertext.clone(),
				.sharedSecret = sharedSecret.clone(),
			};
		}
	};
} // namespace Cryptography
