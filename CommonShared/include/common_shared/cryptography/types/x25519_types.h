// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/cryptography/utils/erasable_data.h"

namespace Cryptography
{
	constexpr std::size_t X25519KeySize = 32;

	using X25519PublicKey = ByteSequence<ByteSequenceTag::X25519PublicKey, X25519KeySize>;
	using X25519SecretKey = ByteSequence<ByteSequenceTag::X25519SecretKey, X25519KeySize>;

	using X25519SharedSecret = ByteSequence<ByteSequenceTag::X25519SharedSecret, X25519KeySize>;

	struct X25519Keypair
	{
		X25519PublicKey publicKey;
		X25519SecretKey secretKey;

		[[nodiscard]] X25519Keypair clone() const noexcept
		{
			return X25519Keypair{
				.publicKey = publicKey.clone(),
				.secretKey = secretKey.clone(),
			};
		}
	};
} // namespace Cryptography
