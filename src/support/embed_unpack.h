// MIT License, see LICENSE
// Copyright (c) 2026 karurochari
// Copyright (c) 2026 lazy-eggplant

#pragma once
#include <cstddef>
#include <cstring>

namespace Ftl {

// Decoder for the dependency-free LZ4 block format produced by src/tools/lz4_pack.h.
inline bool unpack_embedded(const char* src, std::size_t src_size, char* dst, std::size_t dst_size) {
    const unsigned char* ip = reinterpret_cast<const unsigned char*>(src);
    const unsigned char* const iend = ip + src_size;
    unsigned char* op = reinterpret_cast<unsigned char*>(dst);
    unsigned char* const oend = op + dst_size;

    while (ip < iend) {
        const unsigned token = *ip++;
        std::size_t lit = token >> 4;
        if (lit == 15) {
            unsigned char b;
            do {
                if (ip >= iend) return false;
                b = *ip++;
                lit += b;
            } while (b == 255);
        }
        if (lit > static_cast<std::size_t>(iend - ip) || lit > static_cast<std::size_t>(oend - op)) return false;
        if (lit) {
            std::memcpy(op, ip, lit);
            ip += lit;
            op += lit;
        }
        if (ip == iend) break;
        if (iend - ip < 2) return false;
        const std::size_t offset = static_cast<std::size_t>(ip[0]) | (static_cast<std::size_t>(ip[1]) << 8);
        ip += 2;
        if (!offset || offset > static_cast<std::size_t>(op - reinterpret_cast<unsigned char*>(dst))) return false;
        std::size_t match = token & 15;
        if (match == 15) {
            unsigned char b;
            do {
                if (ip >= iend) return false;
                b = *ip++;
                match += b;
            } while (b == 255);
        }
        match += 4;
        if (match > static_cast<std::size_t>(oend - op)) return false;
        const unsigned char* from = op - offset;
        if (offset >= match) {
            std::memcpy(op, from, match);
            op += match;
        } else {
            for (std::size_t k = 0; k < match; ++k) *op++ = *from++;
        }
    }
    return op == oend;
}

}
