// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <optional>

#include "common_shared/cryptography/types/x25519_types.h"

namespace Cryptography
{
	[[nodiscard]] X25519Keypair generateKeypair_x25519() noexcept;

	[[nodiscard]] std::optional<X25519SharedSecret> diffieHellman_x25519(const X25519SecretKey& secretKey, const X25519PublicKey& publicKey) noexcept;
}
