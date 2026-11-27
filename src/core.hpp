/*
 * SeekerPS5 - lightweight containers and byte buffer.
 * Copyright (C) 2026 Richie133
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The native-app baseline links operator new/delete and the C library from
 * libSceLibcInternal, but not the out-of-line libc++ runtime. These minimal
 * POD-oriented containers avoid pulling std::string / std::vector symbols
 * while giving us growable storage for the Soulseek client.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

namespace seeker
{

// Growable array for trivially-relocatable element types (POD structs).
template <typename T> class Vec
{
  public:
    Vec() noexcept = default;
    ~Vec()
    {
        ::operator delete(data_);
    }
    Vec(const Vec &) = delete;
    Vec &operator=(const Vec &) = delete;

    std::size_t size() const noexcept
    {
        return size_;
    }
    bool empty() const noexcept
    {
        return size_ == 0;
    }
    T *data() noexcept
    {
        return data_;
    }
    const T *data() const noexcept
    {
        return data_;
    }
    T &operator[](std::size_t i) noexcept
    {
        return data_[i];
    }
    const T &operator[](std::size_t i) const noexcept
    {
        return data_[i];
    }

    void clear() noexcept
    {
        size_ = 0;
    }

    void reserve(std::size_t want)
    {
        if (want <= capacity_)
            return;
        std::size_t cap = capacity_ ? capacity_ : 8;
        while (cap < want)
            cap *= 2;
        T *fresh = static_cast<T *>(::operator new(cap * sizeof(T)));
        if (data_ && size_)
            std::memcpy(fresh, data_, size_ * sizeof(T));
        ::operator delete(data_);
        data_ = fresh;
        capacity_ = cap;
    }

    void push_back(const T &value)
    {
        reserve(size_ + 1);
        data_[size_++] = value;
    }

    T &push_blank()
    {
        reserve(size_ + 1);
        T &slot = data_[size_++];
        std::memset(&slot, 0, sizeof(T));
        return slot;
    }

    void pop_back() noexcept
    {
        if (size_)
            --size_;
    }

    void remove_at(std::size_t i) noexcept
    {
        if (i >= size_)
            return;
        for (std::size_t j = i + 1; j < size_; ++j)
            data_[j - 1] = data_[j];
        --size_;
    }

    T *begin() noexcept
    {
        return data_;
    }
    T *end() noexcept
    {
        return data_ + size_;
    }

  private:
    T *data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
};

// Growable byte buffer used for socket IO and Soulseek message packing.
// Little-endian helpers match the Soulseek wire format.
class ByteBuf
{
  public:
    ByteBuf() noexcept = default;
    ~ByteBuf()
    {
        ::operator delete(data_);
    }
    ByteBuf(const ByteBuf &) = delete;
    ByteBuf &operator=(const ByteBuf &) = delete;

    const std::uint8_t *data() const noexcept
    {
        return data_;
    }
    std::uint8_t *data() noexcept
    {
        return data_;
    }
    std::size_t size() const noexcept
    {
        return size_;
    }
    void clear() noexcept
    {
        size_ = 0;
        read_ = 0;
    }

    void ensure(std::size_t extra)
    {
        if (size_ + extra <= capacity_)
            return;
        std::size_t cap = capacity_ ? capacity_ : 256;
        while (cap < size_ + extra)
            cap *= 2;
        auto *fresh = static_cast<std::uint8_t *>(::operator new(cap));
        if (data_ && size_)
            std::memcpy(fresh, data_, size_);
        ::operator delete(data_);
        data_ = fresh;
        capacity_ = cap;
    }

    void raw(const void *bytes, std::size_t n)
    {
        ensure(n);
        std::memcpy(data_ + size_, bytes, n);
        size_ += n;
    }
    void u8(std::uint8_t v)
    {
        ensure(1);
        data_[size_++] = v;
    }
    void u16(std::uint16_t v)
    {
        ensure(2);
        data_[size_++] = static_cast<std::uint8_t>(v);
        data_[size_++] = static_cast<std::uint8_t>(v >> 8);
    }
    void u32(std::uint32_t v)
    {
        ensure(4);
        for (int i = 0; i < 4; ++i)
            data_[size_++] = static_cast<std::uint8_t>(v >> (i * 8));
    }
    void u64(std::uint64_t v)
    {
        ensure(8);
        for (int i = 0; i < 8; ++i)
            data_[size_++] = static_cast<std::uint8_t>(v >> (i * 8));
    }
    void str(const char *s)
    {
        std::uint32_t n = s ? static_cast<std::uint32_t>(std::strlen(s)) : 0;
        u32(n);
        if (n)
            raw(s, n);
    }

    // --- read side ---
    void rewind() noexcept
    {
        read_ = 0;
    }
    std::size_t remaining() const noexcept
    {
        return size_ > read_ ? size_ - read_ : 0;
    }
    bool take(void *out, std::size_t n) noexcept
    {
        if (remaining() < n)
            return false;
        std::memcpy(out, data_ + read_, n);
        read_ += n;
        return true;
    }
    std::uint8_t ru8() noexcept
    {
        if (remaining() < 1)
            return 0;
        return data_[read_++];
    }
    std::uint16_t ru16() noexcept
    {
        std::uint16_t v = 0;
        if (remaining() < 2)
        {
            read_ = size_;
            return 0;
        }
        v = static_cast<std::uint16_t>(data_[read_] | (data_[read_ + 1] << 8));
        read_ += 2;
        return v;
    }
    std::uint32_t ru32() noexcept
    {
        if (remaining() < 4)
        {
            read_ = size_;
            return 0;
        }
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i)
            v |= static_cast<std::uint32_t>(data_[read_ + i]) << (i * 8);
        read_ += 4;
        return v;
    }
    std::uint64_t ru64() noexcept
    {
        if (remaining() < 8)
        {
            read_ = size_;
            return 0;
        }
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i)
            v |= static_cast<std::uint64_t>(data_[read_ + i]) << (i * 8);
        read_ += 8;
        return v;
    }
    // Reads a Soulseek string into dst (NUL-terminated, truncated to cap).
    void rstr(char *dst, std::size_t cap) noexcept
    {
        std::uint32_t n = ru32();
        std::size_t avail = remaining();
        if (n > avail)
            n = static_cast<std::uint32_t>(avail);
        std::size_t copy = n < cap - 1 ? n : cap - 1;
        if (copy)
            std::memcpy(dst, data_ + read_, copy);
        dst[copy] = '\0';
        read_ += n;
    }
    void skip(std::size_t n) noexcept
    {
        read_ += (n <= remaining()) ? n : remaining();
    }
    // Drops n consumed bytes from the front (for stream framing).
    void consume_front(std::size_t n) noexcept
    {
        if (n >= size_)
        {
            size_ = 0;
            read_ = 0;
            return;
        }
        std::memmove(data_, data_ + n, size_ - n);
        size_ -= n;
        if (read_ > n)
            read_ -= n;
        else
            read_ = 0;
    }

  private:
    std::uint8_t *data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
    std::size_t read_ = 0;
};

// Safe fixed-string copy helper.
inline void copy_str(char *dst, std::size_t cap, const char *src) noexcept
{
    if (!cap)
        return;
    std::size_t n = src ? std::strlen(src) : 0;
    if (n > cap - 1)
        n = cap - 1;
    if (n)
        std::memcpy(dst, src, n);
    dst[n] = '\0';
}

} // namespace seeker
