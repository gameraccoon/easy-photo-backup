// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <optional>

#include "common_shared/cryptography/types/kem_types.h"

namespace Cryptography
{
	[[nodiscard]] KemKeypair generateKeypair_mlkem768() noexcept;

	[[nodiscard]] std::optional<KemEncapsResult> encapsulate_mlkem768(const KemPublicKey& publicKey) noexcept;
	[[nodiscard]] std::optional<KemSharedSecret> decapsulate_mlkem768(const KemSecretKey& secretKey, const KemCiphertext& ciphertext) noexcept;
} // namespace Cryptography
