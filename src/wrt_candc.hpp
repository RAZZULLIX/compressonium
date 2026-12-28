// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Compressonium. It is free software: you can redistribute
// it and/or modify it under the terms of the GNU General Public License as
// published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
// see LICENSE for the full terms.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

// R-111/R-128 candidate C: reversible relabelling of the full-coverage WRT
// stream.  It swaps the two case flags and the escape marker with three low
// byte values that are absent from the WRT alphabet (the fx2wrt byte
// permutation maps ':' '=' '?' into the J..O range), so no literal payload
// symbols collide.  The map is an involution: the same transform inverts it.
namespace wrt_candc {

static constexpr uint8_t kVersion = 1;
static constexpr uint8_t kCandcSwaps[3][2] = {
    {0x40u, 0x3du}, // capitalized-word flag <-> '=' (absent)
    {0x0cu, 0x3fu}, // escape marker        <-> '?' (absent)
    {0x07u, 0x3au}, // all-caps-word flag   <-> ':' (absent)
};

static inline const std::array<uint8_t, 256>& table() {
    static const std::array<uint8_t, 256> t = []() {
        std::array<uint8_t, 256> a{};
        for (int i = 0; i < 256; ++i) a[i] = static_cast<uint8_t>(i);
        for (int k = 0; k < 3; ++k) {
            uint8_t x = kCandcSwaps[k][0];
            uint8_t y = kCandcSwaps[k][1];
            a[x] = y;
            a[y] = x;
        }
        return a;
    }();
    return t;
}

static inline void transform(std::vector<uint8_t>& v) {
    const auto& t = table();
    for (uint8_t& b : v) b = t[b];
}

} // namespace wrt_candc
