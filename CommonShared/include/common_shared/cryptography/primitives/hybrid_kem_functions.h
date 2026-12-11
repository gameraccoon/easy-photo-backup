// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/cryptography/types/hybrid_kem_types.h"

namespace Cryptography
{
	[[nodiscard]] HybridKeypair generateKeypair_hybrid() noexcept;
} // namespace Cryptography
