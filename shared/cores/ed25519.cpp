// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Self-contained RFC 8032 Ed25519 signature verifier (SHA-512 + GF(2^255-19) Edwards curve math).

#include "ed25519.h"

#include <array>
#include <cctype>
#include <cstring>

namespace Cores {

namespace {

// ---- SHA-512 (FIPS 180-4) ----

struct Sha512 {
    uint64_t h[8]{
        0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL,
    };
    uint8_t buf[128]{};
    size_t buf_len{0};
    uint64_t total_lo{0};
    uint64_t total_hi{0};

    static uint64_t Rotr(uint64_t x, int n) { return (x >> n) | (x << (64 - n)); }

    void Compress(const uint8_t block[128]) {
        static constexpr uint64_t K[80] = {
            0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
            0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
            0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
            0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
            0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
            0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
            0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
            0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
            0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
            0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
            0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
            0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
            0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
            0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
            0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
            0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
            0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
            0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
            0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
            0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
        };
        uint64_t w[80];
        for (int i = 0; i < 16; ++i) {
            w[i] = (uint64_t(block[i * 8 + 0]) << 56) | (uint64_t(block[i * 8 + 1]) << 48) |
                   (uint64_t(block[i * 8 + 2]) << 40) | (uint64_t(block[i * 8 + 3]) << 32) |
                   (uint64_t(block[i * 8 + 4]) << 24) | (uint64_t(block[i * 8 + 5]) << 16) |
                   (uint64_t(block[i * 8 + 6]) << 8) | uint64_t(block[i * 8 + 7]);
        }
        for (int i = 16; i < 80; ++i) {
            const uint64_t s0 = Rotr(w[i - 15], 1) ^ Rotr(w[i - 15], 8) ^ (w[i - 15] >> 7);
            const uint64_t s1 = Rotr(w[i - 2], 19) ^ Rotr(w[i - 2], 61) ^ (w[i - 2] >> 6);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint64_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint64_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 80; ++i) {
            const uint64_t S1 = Rotr(e, 14) ^ Rotr(e, 18) ^ Rotr(e, 41);
            const uint64_t ch = (e & f) ^ ((~e) & g);
            const uint64_t temp1 = hh + S1 + ch + K[i] + w[i];
            const uint64_t S0 = Rotr(a, 28) ^ Rotr(a, 34) ^ Rotr(a, 39);
            const uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint64_t temp2 = S0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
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

    void Update(const uint8_t* data, size_t len) {
        const uint64_t bits_lo = uint64_t(len) << 3;
        const uint64_t bits_hi = uint64_t(len) >> 61;
        total_lo += bits_lo;
        if (total_lo < bits_lo) {
            ++total_hi;
        }
        total_hi += bits_hi;
        size_t pos = 0;
        if (buf_len > 0) {
            const size_t take = (128 - buf_len < len) ? (128 - buf_len) : len;
            std::memcpy(buf + buf_len, data, take);
            buf_len += take;
            pos += take;
            if (buf_len == 128) {
                Compress(buf);
                buf_len = 0;
            }
        }
        while (pos + 128 <= len) {
            Compress(data + pos);
            pos += 128;
        }
        if (pos < len) {
            buf_len = len - pos;
            std::memcpy(buf, data + pos, buf_len);
        }
    }

    void Finish(uint8_t out[64]) {
        buf[buf_len++] = 0x80;
        if (buf_len > 112) {
            std::memset(buf + buf_len, 0, 128 - buf_len);
            Compress(buf);
            buf_len = 0;
        }
        std::memset(buf + buf_len, 0, 112 - buf_len);
        for (int i = 0; i < 8; ++i) {
            buf[112 + i] = static_cast<uint8_t>(total_hi >> (56 - i * 8));
            buf[120 + i] = static_cast<uint8_t>(total_lo >> (56 - i * 8));
        }
        Compress(buf);
        for (int i = 0; i < 8; ++i) {
            for (int j = 0; j < 8; ++j) {
                out[i * 8 + j] = static_cast<uint8_t>(h[i] >> (56 - j * 8));
            }
        }
    }
};

// ---- GF(2^255 - 19) arithmetic (16 signed 16-bit limbs, TweetNaCl style) ----

using Fe = std::array<int64_t, 16>;

void Car25519(Fe& o) {
    for (int i = 0; i < 16; ++i) {
        o[i] += (1LL << 16);
        const int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}

void Sel25519(Fe& p, Fe& q, int b) {
    const int64_t c = ~(b - 1);
    for (int i = 0; i < 16; ++i) {
        const int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

void Pack25519(uint8_t out[32], const Fe& n) {
    Fe t = n;
    Car25519(t);
    Car25519(t);
    Car25519(t);
    Fe m{};
    for (int j = 0; j < 2; ++j) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; ++i) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        const int b = static_cast<int>((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        Sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; ++i) {
        out[2 * i] = static_cast<uint8_t>(t[i] & 0xff);
        out[2 * i + 1] = static_cast<uint8_t>(t[i] >> 8);
    }
}

Fe Unpack25519(const uint8_t in[32]) {
    Fe o{};
    for (int i = 0; i < 16; ++i) {
        o[i] = int64_t(in[2 * i]) + (int64_t(in[2 * i + 1]) << 8);
    }
    o[15] &= 0x7fff;
    return o;
}

Fe FeAdd(const Fe& a, const Fe& b) {
    Fe o{};
    for (int i = 0; i < 16; ++i) {
        o[i] = a[i] + b[i];
    }
    return o;
}

Fe FeSub(const Fe& a, const Fe& b) {
    Fe o{};
    for (int i = 0; i < 16; ++i) {
        o[i] = a[i] - b[i];
    }
    return o;
}

Fe FeMul(const Fe& a, const Fe& b) {
    int64_t t[31]{};
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j) {
            t[i + j] += a[i] * b[j];
        }
    }
    for (int i = 0; i < 15; ++i) {
        t[i] += 38 * t[i + 16];
    }
    Fe o{};
    for (int i = 0; i < 16; ++i) {
        o[i] = t[i];
    }
    Car25519(o);
    Car25519(o);
    return o;
}

Fe FeSq(const Fe& a) { return FeMul(a, a); }

Fe FeInv(const Fe& i) {
    Fe c = i;
    for (int a = 253; a >= 0; --a) {
        c = FeSq(c);
        if (a != 2 && a != 4) {
            c = FeMul(c, i);
        }
    }
    return c;
}

Fe FePow2523(const Fe& i) {
    Fe c = i;
    for (int a = 250; a >= 0; --a) {
        c = FeSq(c);
        if (a != 1) {
            c = FeMul(c, i);
        }
    }
    return c;
}

bool FeNeq(const Fe& a, const Fe& b) {
    uint8_t c[32], d[32];
    Pack25519(c, a);
    Pack25519(d, b);
    return std::memcmp(c, d, 32) != 0;
}

int FePar(const Fe& a) {
    uint8_t d[32];
    Pack25519(d, a);
    return d[0] & 1;
}

// Constants: d = -121665/121666 mod p, d2 = 2*d, I = sqrt(-1) mod p, base point (Bx, By).
constexpr Fe kFe0 = {0};
constexpr Fe kFe1 = {1};
constexpr Fe kD = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
                   0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
constexpr Fe kD2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
                    0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
constexpr Fe kSqrtM1 = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
                        0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};
constexpr Fe kBx = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
                    0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
constexpr Fe kBy = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
                    0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};

struct Point {
    Fe x, y, z, t;
};

void PointAdd(Point& p, const Point& q) {
    const Fe a = FeMul(FeSub(p.y, p.x), FeSub(q.y, q.x));
    const Fe b = FeMul(FeAdd(p.y, p.x), FeAdd(q.y, q.x));
    const Fe c = FeMul(FeMul(p.t, q.t), kD2);
    const Fe d = FeMul(p.z, FeAdd(q.z, q.z));
    const Fe e = FeSub(b, a);
    const Fe f = FeSub(d, c);
    const Fe g = FeAdd(d, c);
    const Fe h = FeAdd(b, a);
    p.x = FeMul(e, f);
    p.y = FeMul(h, g);
    p.z = FeMul(g, f);
    p.t = FeMul(e, h);
}

void CSwap(Point& p, Point& q, int b) {
    Sel25519(p.x, q.x, b);
    Sel25519(p.y, q.y, b);
    Sel25519(p.z, q.z, b);
    Sel25519(p.t, q.t, b);
}

Point ScalarMult(Point q, const uint8_t s[32]) {
    Point p{kFe0, kFe1, kFe1, kFe0};
    for (int i = 255; i >= 0; --i) {
        const int b = (s[i / 8] >> (i & 7)) & 1;
        CSwap(p, q, b);
        PointAdd(q, p);
        PointAdd(p, p);
        CSwap(p, q, b);
    }
    return p;
}

Point ScalarMultBase(const uint8_t s[32]) {
    const Point base{kBx, kBy, kFe1, FeMul(kBx, kBy)};
    return ScalarMult(base, s);
}

void PackPoint(uint8_t out[32], const Point& p) {
    const Fe zi = FeInv(p.z);
    const Fe tx = FeMul(p.x, zi);
    const Fe ty = FeMul(p.y, zi);
    Pack25519(out, ty);
    out[31] ^= static_cast<uint8_t>(FePar(tx) << 7);
}

bool UnpackNeg(Point& r, const uint8_t p[32]) {
    // Reject non-canonical y >= 2^255 - 19 per RFC 8032.
    uint8_t y_check[32];
    std::memcpy(y_check, p, 32);
    y_check[31] &= 0x7f;
    static constexpr uint8_t kP[32] = {0xed, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                       0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                       0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                       0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f};
    bool less = false;
    for (int i = 31; i >= 0; --i) {
        if (y_check[i] < kP[i]) {
            less = true;
            break;
        }
        if (y_check[i] > kP[i]) {
            return false;
        }
    }
    if (!less) {
        return false;
    }

    r.y = Unpack25519(p);
    r.z = kFe1;
    const Fe num = FeSub(FeSq(r.y), kFe1);
    const Fe den = FeAdd(FeMul(FeSq(r.y), kD), kFe1);
    const Fe den2 = FeSq(den);
    const Fe den4 = FeSq(den2);
    const Fe den6 = FeMul(den4, den2);
    const Fe t0 = FeMul(FeMul(num, den6), den); // num * den^7
    r.x = FeMul(FeMul(num, FeMul(den2, den)), FePow2523(t0));
    const Fe chk = FeMul(FeSq(r.x), den);
    if (FeNeq(chk, num)) {
        r.x = FeMul(r.x, kSqrtM1);
    }
    if (FeNeq(FeMul(FeSq(r.x), den), num)) {
        return false;
    }
    const int sign = p[31] >> 7;
    uint8_t x_bytes[32];
    Pack25519(x_bytes, r.x);
    bool x_zero = true;
    for (uint8_t b : x_bytes) {
        if (b != 0) {
            x_zero = false;
            break;
        }
    }
    if (x_zero && sign == 1) {
        return false;
    }
    // UnpackNeg negates x relative to the encoded point so that s*B + (-h)*A == R is verified
    // via s*B + h*(-A) == R.
    if (FePar(r.x) == sign) {
        r.x = FeSub(kFe0, r.x);
    }
    r.t = FeMul(r.x, r.y);
    return true;
}

// Group order L = 2^252 + 27742317777372353535851937790883648493 (little-endian).
constexpr uint8_t kL[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
                            0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10};

bool ScalarLessThanL(const uint8_t s[32]) {
    for (int i = 31; i >= 0; --i) {
        if (s[i] < kL[i]) {
            return true;
        }
        if (s[i] > kL[i]) {
            return false;
        }
    }
    return false;
}

void ReduceModL(uint8_t out[32], const uint8_t in[64]) {
    int64_t x[64];
    for (int i = 0; i < 64; ++i) {
        x[i] = in[i];
    }
    for (int i = 63; i >= 32; --i) {
        int64_t carry = 0;
        for (int j = i - 32, k = i - 12; j < k; ++j) {
            x[j] += carry - 16 * x[i] * static_cast<int64_t>(kL[j - (i - 32)]);
            carry = (x[j] + 128) >> 8;
            x[j] -= carry << 8;
        }
        x[i - 12] += carry;
        x[i] = 0;
    }
    int64_t carry = 0;
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - (x[31] >> 4) * static_cast<int64_t>(kL[j]);
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) {
        x[j] -= carry * static_cast<int64_t>(kL[j]);
    }
    for (int i = 0; i < 32; ++i) {
        x[i + 1] += x[i] >> 8;
        out[i] = static_cast<uint8_t>(x[i] & 255);
    }
}

bool DecodeHex(std::string_view hex, uint8_t* out, size_t expected_bytes) {
    while (!hex.empty() && std::isspace(static_cast<unsigned char>(hex.front()))) {
        hex.remove_prefix(1);
    }
    while (!hex.empty() && std::isspace(static_cast<unsigned char>(hex.back()))) {
        hex.remove_suffix(1);
    }
    if (hex.size() != expected_bytes * 2) {
        return false;
    }
    const auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < expected_bytes; ++i) {
        const int hi = nibble(hex[2 * i]);
        const int lo = nibble(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

} // namespace

bool VerifyEd25519(const uint8_t* message, size_t length, const uint8_t signature[64],
                   const uint8_t public_key[32]) {
    if ((message == nullptr && length > 0) || signature == nullptr || public_key == nullptr) {
        return false;
    }
    // Reject non-canonical S >= L per RFC 8032.
    if (!ScalarLessThanL(signature + 32)) {
        return false;
    }
    Point neg_a;
    if (!UnpackNeg(neg_a, public_key)) {
        return false;
    }
    uint8_t h_full[64];
    Sha512 sha;
    sha.Update(signature, 32);
    sha.Update(public_key, 32);
    if (length > 0) {
        sha.Update(message, length);
    }
    sha.Finish(h_full);
    uint8_t h[32];
    ReduceModL(h, h_full);

    Point p = ScalarMult(neg_a, h);
    const Point q = ScalarMultBase(signature + 32);
    PointAdd(p, q);
    uint8_t r_check[32];
    PackPoint(r_check, p);
    return std::memcmp(r_check, signature, 32) == 0;
}

bool VerifyEd25519Hex(std::string_view message, std::string_view signature_hex,
                      std::string_view public_key_hex) {
    uint8_t sig[64];
    uint8_t pub[32];
    if (!DecodeHex(signature_hex, sig, 64) || !DecodeHex(public_key_hex, pub, 32)) {
        return false;
    }
    return VerifyEd25519(reinterpret_cast<const uint8_t*>(message.data()), message.size(), sig, pub);
}

} // namespace Cores
