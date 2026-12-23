#include "crypto.hpp"
#include "platform.hpp"

#include <cstring>
#include <vector>

namespace kalideck::crypto {

namespace {

inline std::uint32_t rotr32(std::uint32_t x, std::uint32_t n) { return (x >> n) | (x << (32 - n)); }
inline std::uint32_t rotl32(std::uint32_t x, std::uint32_t n) { return (x << n) | (x >> (32 - n)); }

inline std::uint32_t load_be32(const unsigned char* p) {
  return (static_cast<std::uint32_t>(p[0]) << 24) |
         (static_cast<std::uint32_t>(p[1]) << 16) |
         (static_cast<std::uint32_t>(p[2]) << 8) |
         static_cast<std::uint32_t>(p[3]);
}

inline void store_be32(unsigned char* p, std::uint32_t v) {
  p[0] = static_cast<unsigned char>((v >> 24) & 0xff);
  p[1] = static_cast<unsigned char>((v >> 16) & 0xff);
  p[2] = static_cast<unsigned char>((v >> 8) & 0xff);
  p[3] = static_cast<unsigned char>(v & 0xff);
}

inline void store_be64(unsigned char* p, std::uint64_t v) {
  for (int i = 7; i >= 0; --i) {
    p[i] = static_cast<unsigned char>(v & 0xff);
    v >>= 8;
  }
}

constexpr std::array<std::uint32_t, 64> kSha256K = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

void sha256_compress(std::uint32_t h[8], const unsigned char block[64]) {
  std::uint32_t w[64]{};
  for (int i = 0; i < 16; ++i) w[i] = load_be32(block + i * 4);
  for (int i = 16; i < 64; ++i) {
    std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
    std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
  std::uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; ++i) {
    std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
    std::uint32_t ch = (e & f) ^ ((~e) & g);
    std::uint32_t t1 = hh + S1 + ch + kSha256K[i] + w[i];
    std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
    std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    std::uint32_t t2 = S0 + maj;
    hh = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  h[0] += a;
  h[1] += b;
  h[2] += c;
  h[3] += d;
  h[4] += e;
  h[5] += f;
  h[6] += g;
  h[7] += hh;
}

}  // namespace

Digest256 sha256(const unsigned char* data, std::size_t len) {
  std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::size_t off = 0;
  while (len - off >= 64) {
    sha256_compress(h, data + off);
    off += 64;
  }
  unsigned char tail[128]{};
  std::size_t rem = len - off;
  if (rem > 0) std::memcpy(tail, data + off, rem);
  tail[rem] = 0x80;
  std::size_t pad_blocks = (rem + 9 <= 64) ? 64 : 128;
  store_be64(tail + pad_blocks - 8, static_cast<std::uint64_t>(len) * 8);
  sha256_compress(h, tail);
  if (pad_blocks == 128) sha256_compress(h, tail + 64);

  Digest256 out{};
  for (int i = 0; i < 8; ++i) store_be32(out.data() + i * 4, h[i]);
  return out;
}

Digest256 sha256(std::string_view data) {
  return sha256(reinterpret_cast<const unsigned char*>(data.data()), data.size());
}

Digest256 hmac_sha256(std::string_view key, std::string_view msg) {
  unsigned char kblock[64]{};
  if (key.size() > 64) {
    Digest256 kh = sha256(key);
    std::memcpy(kblock, kh.data(), kh.size());
  } else if (!key.empty()) {
    std::memcpy(kblock, key.data(), key.size());
  }
  std::string inner;
  inner.reserve(64 + msg.size());
  for (int i = 0; i < 64; ++i) inner.push_back(static_cast<char>(kblock[i] ^ 0x36));
  inner.append(msg.data(), msg.size());
  Digest256 ih = sha256(inner);

  std::string outer;
  outer.reserve(64 + 32);
  for (int i = 0; i < 64; ++i) outer.push_back(static_cast<char>(kblock[i] ^ 0x5c));
  outer.append(reinterpret_cast<const char*>(ih.data()), ih.size());
  return sha256(outer);
}

Digest256 pbkdf2_hmac_sha256(std::string_view password,
                              const unsigned char* salt, std::size_t salt_len,
                              std::uint32_t iterations) {
  if (iterations == 0) iterations = 1;
  std::string salt_blk(reinterpret_cast<const char*>(salt), salt_len);
  salt_blk.push_back(0);
  salt_blk.push_back(0);
  salt_blk.push_back(0);
  salt_blk.push_back(1);
  Digest256 u = hmac_sha256(password, salt_blk);
  Digest256 t = u;
  for (std::uint32_t i = 1; i < iterations; ++i) {
    u = hmac_sha256(password, std::string_view(reinterpret_cast<const char*>(u.data()), u.size()));
    for (std::size_t j = 0; j < t.size(); ++j) t[j] ^= u[j];
  }
  return t;
}

std::string make_password_hash(std::string_view password, std::uint32_t iterations) {
  unsigned char salt[16]{};
  if (!plat::secure_random_bytes(salt, sizeof(salt))) return {};
  Digest256 dk = pbkdf2_hmac_sha256(password, salt, sizeof(salt), iterations);
  return "pbkdf2-sha256$" + std::to_string(iterations) + "$" +
         hex_encode(salt, sizeof(salt)) + "$" + hex_encode(dk.data(), dk.size());
}

bool verify_password_hash(std::string_view password, std::string_view encoded) {
  auto parts = plat::split(std::string(encoded), '$');
  if (parts.size() != 4 || parts[0] != "pbkdf2-sha256") return false;
  std::uint32_t iters = 0;
  try {
    unsigned long v = std::stoul(parts[1]);
    if (v < 1000 || v > 5000000) return false;
    iters = static_cast<std::uint32_t>(v);
  } catch (...) {
    return false;
  }
  std::string salt, expected;
  if (!hex_decode(parts[2], salt) || salt.size() < 8) return false;
  if (!hex_decode(parts[3], expected) || expected.size() != 32) return false;
  Digest256 got = pbkdf2_hmac_sha256(
      password, reinterpret_cast<const unsigned char*>(salt.data()), salt.size(), iters);
  return constant_time_eq(got.data(), reinterpret_cast<const unsigned char*>(expected.data()), 32);
}

Digest160 sha1_ws_only(std::string_view data) {
  std::uint32_t h[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
  std::vector<unsigned char> msg(data.begin(), data.end());
  std::uint64_t bit_len = static_cast<std::uint64_t>(msg.size()) * 8;
  msg.push_back(0x80);
  while ((msg.size() % 64) != 56) msg.push_back(0);
  unsigned char len_be[8]{};
  store_be64(len_be, bit_len);
  msg.insert(msg.end(), len_be, len_be + 8);

  for (std::size_t off = 0; off < msg.size(); off += 64) {
    std::uint32_t w[80]{};
    for (int i = 0; i < 16; ++i) w[i] = load_be32(msg.data() + off + i * 4);
    for (int i = 16; i < 80; ++i) w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      std::uint32_t f = 0, k = 0;
      if (i < 20) {
        f = (b & c) | ((~b) & d);
        k = 0x5a827999;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ed9eba1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8f1bbcdc;
      } else {
        f = b ^ c ^ d;
        k = 0xca62c1d6;
      }
      std::uint32_t t = rotl32(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rotl32(b, 30);
      b = a;
      a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }
  Digest160 out{};
  for (int i = 0; i < 5; ++i) store_be32(out.data() + i * 4, h[i]);
  return out;
}

bool constant_time_eq(const unsigned char* a, const unsigned char* b, std::size_t len) {
  volatile unsigned char diff = 0;
  for (std::size_t i = 0; i < len; ++i) diff = static_cast<unsigned char>(diff | (a[i] ^ b[i]));
  return diff == 0;
}

bool constant_time_eq(std::string_view a, std::string_view b) {
  Digest256 ha = sha256(a);
  Digest256 hb = sha256(b);
  return constant_time_eq(ha.data(), hb.data(), ha.size());
}

std::string hex_encode(const unsigned char* data, std::size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.resize(len * 2);
  for (std::size_t i = 0; i < len; ++i) {
    out[i * 2] = kHex[(data[i] >> 4) & 0xf];
    out[i * 2 + 1] = kHex[data[i] & 0xf];
  }
  return out;
}

bool hex_decode(std::string_view hex, std::string& out) {
  if (hex.size() % 2 != 0) return false;
  auto val = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  out.clear();
  out.reserve(hex.size() / 2);
  for (std::size_t i = 0; i < hex.size(); i += 2) {
    int hi = val(hex[i]), lo = val(hex[i + 1]);
    if (hi < 0 || lo < 0) return false;
    out.push_back(static_cast<char>((hi << 4) | lo));
  }
  return true;
}

std::string base64_encode(const unsigned char* data, std::size_t len, bool url_safe, bool pad) {
  static constexpr char kStd[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  static constexpr char kUrl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  const char* tbl = url_safe ? kUrl : kStd;
  std::string out;
  out.reserve(((len + 2) / 3) * 4);
  for (std::size_t i = 0; i < len; i += 3) {
    std::uint32_t v = static_cast<std::uint32_t>(data[i]) << 16;
    if (i + 1 < len) v |= static_cast<std::uint32_t>(data[i + 1]) << 8;
    if (i + 2 < len) v |= static_cast<std::uint32_t>(data[i + 2]);
    out.push_back(tbl[(v >> 18) & 0x3f]);
    out.push_back(tbl[(v >> 12) & 0x3f]);
    if (i + 1 < len) out.push_back(tbl[(v >> 6) & 0x3f]);
    else if (pad) out.push_back('=');
    if (i + 2 < len) out.push_back(tbl[v & 0x3f]);
    else if (pad) out.push_back('=');
  }
  return out;
}

std::string random_hex(std::size_t num_bytes) {
  std::vector<unsigned char> buf(num_bytes);
  if (!plat::secure_random_bytes(buf.data(), buf.size())) return {};
  return hex_encode(buf.data(), buf.size());
}

std::string random_base64url(std::size_t num_bytes) {
  std::vector<unsigned char> buf(num_bytes);
  if (!plat::secure_random_bytes(buf.data(), buf.size())) return {};
  return base64_encode(buf.data(), buf.size(), true, false);
}

}  // namespace kalideck::crypto
