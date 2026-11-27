/*
 * SeekerPS5 - compact MD5 (RFC 1321) for the Soulseek login checksum.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Soulseek login sends md5(username + password) as a lowercase hex string.
 * This is an independent, self-contained implementation.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace seeker
{

class Md5
{
  public:
    Md5() noexcept
    {
        a_ = 0x67452301u;
        b_ = 0xefcdab89u;
        c_ = 0x98badcfeu;
        d_ = 0x10325476u;
        count_ = 0;
        buffered_ = 0;
    }

    void update(const void *data, std::size_t len) noexcept
    {
        const auto *p = static_cast<const std::uint8_t *>(data);
        count_ += static_cast<std::uint64_t>(len) * 8u;
        while (len)
        {
            std::size_t take = 64 - buffered_;
            if (take > len)
                take = len;
            std::memcpy(block_ + buffered_, p, take);
            buffered_ += take;
            p += take;
            len -= take;
            if (buffered_ == 64)
            {
                transform(block_);
                buffered_ = 0;
            }
        }
    }

    // Writes a 33-byte lowercase hex string (32 chars + NUL) to out.
    void hex(char out[33]) noexcept
    {
        std::uint8_t digest[16];
        finish(digest);
        static const char hexd[] = "0123456789abcdef";
        for (int i = 0; i < 16; ++i)
        {
            out[i * 2] = hexd[digest[i] >> 4];
            out[i * 2 + 1] = hexd[digest[i] & 0xf];
        }
        out[32] = '\0';
    }

    static void hex_of(const char *text, char out[33]) noexcept
    {
        Md5 m;
        m.update(text, std::strlen(text));
        m.hex(out);
    }

  private:
    static std::uint32_t rol(std::uint32_t x, int c) noexcept
    {
        return (x << c) | (x >> (32 - c));
    }

    void finish(std::uint8_t digest[16]) noexcept
    {
        std::uint64_t bits = count_;
        std::uint8_t pad = 0x80;
        update(&pad, 1);
        std::uint8_t zero = 0;
        while (buffered_ != 56)
            update(&zero, 1);
        std::uint8_t lenbytes[8];
        for (int i = 0; i < 8; ++i)
            lenbytes[i] = static_cast<std::uint8_t>(bits >> (i * 8));
        update(lenbytes, 8);
        std::uint32_t h[4] = {a_, b_, c_, d_};
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                digest[i * 4 + j] = static_cast<std::uint8_t>(h[i] >> (j * 8));
    }

    void transform(const std::uint8_t block[64]) noexcept
    {
        static const std::uint32_t K[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613,
            0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193,
            0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d,
            0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
            0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122,
            0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
            0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244,
            0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb,
            0xeb86d391};
        static const int S[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                  5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
        std::uint32_t M[16];
        for (int i = 0; i < 16; ++i)
            M[i] = static_cast<std::uint32_t>(block[i * 4]) |
                   (static_cast<std::uint32_t>(block[i * 4 + 1]) << 8) |
                   (static_cast<std::uint32_t>(block[i * 4 + 2]) << 16) |
                   (static_cast<std::uint32_t>(block[i * 4 + 3]) << 24);
        std::uint32_t A = a_, B = b_, C = c_, D = d_;
        for (int i = 0; i < 64; ++i)
        {
            std::uint32_t F;
            int g;
            if (i < 16)
            {
                F = (B & C) | (~B & D);
                g = i;
            }
            else if (i < 32)
            {
                F = (D & B) | (~D & C);
                g = (5 * i + 1) & 15;
            }
            else if (i < 48)
            {
                F = B ^ C ^ D;
                g = (3 * i + 5) & 15;
            }
            else
            {
                F = C ^ (B | ~D);
                g = (7 * i) & 15;
            }
            F = F + A + K[i] + M[g];
            A = D;
            D = C;
            C = B;
            B = B + rol(F, S[i]);
        }
        a_ += A;
        b_ += B;
        c_ += C;
        d_ += D;
    }

    std::uint32_t a_, b_, c_, d_;
    std::uint64_t count_;
    std::uint8_t block_[64];
    std::size_t buffered_;
};

} // namespace seeker
