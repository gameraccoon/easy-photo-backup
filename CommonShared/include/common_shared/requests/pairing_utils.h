// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/cryptography/types/cipher_types.h"
#include "common_shared/cryptography/types/hash_types.h"

namespace PairingUtils
{
	[[nodiscard]] Cryptography::HashResult generateNsdIdentificationHash(const Cryptography::HashResult& chainingKey) noexcept;
	[[nodiscard]] Cryptography::HashResult generateEncryptedRequestIdentificationHash(const Cryptography::HashResult& chainingKey) noexcept;

	// note that this key only used to make the nsd answer look like random data
	// it doesn't need to be rotated, and there is no need to keep forward secrecy
	[[nodiscard]] Cryptography::CipherKey generatensdEncryptionKey(const Cryptography::HashResult& chainingKey) noexcept;
}
