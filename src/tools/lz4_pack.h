// MIT License, see LICENSE
// Copyright (c) 2026 karurochari
// Copyright (c) 2026 lazy-eggplant

#pragma once
#include <cstring>

#include "../support/containers.h"

namespace Embed::Pack {

inline void write_c_literal(String& text, StringView data) {
    text += '"';
    usize line = 0;
    auto plain = [](u8 c) { return c >= 0x20 && c < 0x7f && c != '\\' && c != '"' && c != '?'; };
    for (usize i = 0; i < data.size(); ++i) {
        if (line >= (usize{64} << 10)) {
            text += "\"\n\"";
            line = 0;
        }
        const u8 c = static_cast<u8>(data[i]);
        if (plain(c)) {
            text.push_back(static_cast<char>(c));
            ++line;
        } else {
            text.push_back('\\');
            text.push_back(static_cast<char>('0' + ((c >> 6) & 7)));
            text.push_back(static_cast<char>('0' + ((c >> 3) & 7)));
            text.push_back(static_cast<char>('0' + (c & 7)));
            line += 4;
        }
    }
    text += '"';
}

// Minimal LZ4 block compressor. The decoder is in src/support/embed_unpack.h.
// Keeping the format dependency-free lets the release build stay self-contained.
inline String lz4(const String& input) {
    const u8* in = reinterpret_cast<const u8*>(input.data());
    const usize n = input.size();
    String out;
    if (!n) return out;
    out.reserve(n / 2 + 32);

    constexpr usize hash_bits = 16;
    constexpr usize hash_size = usize{1} << hash_bits;
    Vec<i32> head(hash_size, -1);
    Vec<i32> prev(n, -1);

    auto read32 = [&](usize at) -> u32 {
        u32 value = 0;
        std::memcpy(&value, in + at, sizeof value);
        return value;
    };
    auto hash4 = [&](u32 value) -> usize {
        return (value * 2654435761u) >> (32 - hash_bits);
    };
    auto put_len = [&](usize len) {
        while (len >= 255) {
            out.push_back(static_cast<char>(255));
            len -= 255;
        }
        out.push_back(static_cast<char>(len));
    };
    auto emit = [&](usize from, usize to, u32 match_len, u32 offset, bool has_match) {
        const usize lit = to - from;
        const usize code = has_match ? match_len - 4 : 0;
        u8 token = static_cast<u8>((lit >= 15 ? 15 : lit) << 4);
        if (has_match) token |= static_cast<u8>(code >= 15 ? 15 : code);
        out.push_back(static_cast<char>(token));
        if (lit >= 15) put_len(lit - 15);
        out.append(input.data() + from, lit);
        if (has_match) {
            out.push_back(static_cast<char>(offset & 0xFF));
            out.push_back(static_cast<char>((offset >> 8) & 0xFF));
            if (code >= 15) put_len(code - 15);
        }
    };

    usize anchor = 0, i = 0;
    while (i + 4 <= n) {
        const u32 cur = read32(i);
        const usize h = hash4(cur);
        usize best_len = 0, best_off = 0;
        i32 cand = head[h];
        for (int depth = 0; cand >= 0 && depth < 64; ++depth, cand = prev[static_cast<usize>(cand)]) {
            const usize c = static_cast<usize>(cand);
            if (c >= i || i - c > 65535) continue;
            if (read32(c) != cur) continue;
            usize len = 4;
            while (i + len < n && c + len < n && in[i + len] == in[c + len]) ++len;
            if (len > best_len) {
                best_len = len;
                best_off = i - c;
                if (len > 128) break;
            }
        }
        prev[i] = head[h];
        head[h] = static_cast<i32>(i);
        if (best_len >= 4) {
            emit(anchor, i, static_cast<u32>(best_len), static_cast<u32>(best_off), true);
            const usize end = i + best_len;
            for (usize p = i + 1; p + 4 <= end && p + 4 <= n; ++p) {
                const u32 value = read32(p);
                const usize hp = hash4(value);
                prev[p] = head[hp];
                head[hp] = static_cast<i32>(p);
            }
            i = end;
            anchor = end;
        } else {
            ++i;
        }
    }
    emit(anchor, n, 0, 0, false);
    return out;
}

}
