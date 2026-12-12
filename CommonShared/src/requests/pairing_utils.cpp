// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/requests/pairing_utils.h"

#include "common_shared/cryptography/primitives/hash_functions.h"
#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/network/protocol.h"

namespace PairingUtils
{
	Cryptography::HashResult generateNsdIdentificationHash(const Cryptography::HashResult& chainingKey) noexcept
	{
		return Cryptography::IdentificationTagsUtils::generateIdentificationHash(chainingKey, std::as_bytes(std::span(Protocol::Salts::NsdIdTagSaltString)));
	}

	Cryptography::HashResult generateEncryptedRequestIdentificationHash(const Cryptography::HashResult& chainingKey) noexcept
	{
		return Cryptography::IdentificationTagsUtils::generateIdentificationHash(chainingKey, std::as_bytes(std::span(Protocol::Salts::EncryptedRequestIdTagSaltString)));
	}

	Cryptography::CipherKey generatensdEncryptionKey(const Cryptography::HashResult& chainingKey) noexcept
	{
		Cryptography::HashResult hmac;
		HMAC_blake2b(chainingKey, std::as_bytes(std::span(Protocol::Salts::nsdEncryptionKeySaltString)), hmac);
		Cryptography::CipherKey cipherKey;
		static_assert(Cryptography::HASHLEN >= Cryptography::CipherKeySize, "Could not create cipher key from fewer bits than the key size");
		std::copy(hmac.raw.begin(), hmac.raw.begin() + Cryptography::CipherKeySize, cipherKey.raw.begin());
		return cipherKey;
	}
} // namespace PairingUtils
