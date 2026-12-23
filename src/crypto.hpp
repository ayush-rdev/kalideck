#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace kalideck::crypto {

using Digest256 = std::array<unsigned char, 32>;
using Digest160 = std::array<unsigned char, 20>;

Digest256 sha256(const unsigned char* data, std::size_t len);
Digest256 sha256(std::string_view data);

Digest256 hmac_sha256(std::string_view key, std::string_view msg);

// PBKDF2-HMAC-SHA256 returning a 32-byte derived key.
Digest256 pbkdf2_hmac_sha256(std::string_view password,
                              const unsigned char* salt, std::size_t salt_len,
                              std::uint32_t iterations);

// Stored hash format: pbkdf2-sha256$<iterations>$<salt_hex>$<dk_hex>
std::string make_password_hash(std::string_view password, std::uint32_t iterations = 210000);
bool verify_password_hash(std::string_view password, std::string_view encoded);

// SHA-1 is provided strictly for RFC 6455 Sec-WebSocket-Accept handshakes.
Digest160 sha1_ws_only(std::string_view data);

bool constant_time_eq(const unsigned char* a, const unsigned char* b, std::size_t len);
bool constant_time_eq(std::string_view a, std::string_view b);

std::string hex_encode(const unsigned char* data, std::size_t len);
bool hex_decode(std::string_view hex, std::string& out);

std::string base64_encode(const unsigned char* data, std::size_t len, bool url_safe = false, bool pad = true);
std::string random_hex(std::size_t num_bytes);
std::string random_base64url(std::size_t num_bytes);

}  // namespace kalideck::crypto
