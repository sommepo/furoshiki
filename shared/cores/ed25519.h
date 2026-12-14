// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// RFC 8032 Ed25519 detached signature verification for the public core index.
// Self-contained (no OpenSSL dependency) so desktop Linux, Windows MinGW, and tests share one path.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace Cores {

/// Embedded Ed25519 public key (64 lowercase hex chars, 32 bytes) for the public cores-index branch.
inline constexpr const char* PublicIndexKeyHex =
    "77ddbe8da743553fd1159beb44d71a7411d25d8c6ca0ba58a16821bedd223031";

/// Verifies a raw 64-byte Ed25519 signature over `message` against a 32-byte public key.
[[nodiscard]] bool VerifyEd25519(const uint8_t* message, size_t length, const uint8_t signature[64],
                                 const uint8_t public_key[32]);

/// Verifies a hex-encoded 64-byte Ed25519 signature (whitespace trimmed) over `message` against
/// a hex-encoded 32-byte public key. Returns false on invalid hex or failed verification.
[[nodiscard]] bool VerifyEd25519Hex(std::string_view message, std::string_view signature_hex,
                                    std::string_view public_key_hex = PublicIndexKeyHex);

} // namespace Cores
