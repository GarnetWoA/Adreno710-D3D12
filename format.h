/*
 * Derived from tritonFormat12.c.
 * Copyright 2026 Turing Software LLC
 * SPDX-License-Identifier: MIT
 */
#pragma once

// Host translates API support flags to these compact internal masks.
enum : unsigned { SAMPLE=1, RT=2, BLEND=4, VERTEX=8, MSLOAD=16 };
enum : unsigned { LOAD=1, STORE=2, LOGIC=4 };

static constexpr unsigned char never_msaa[192] = {
    1,1,0,0,0,1,0,0,0,1,0,0,0,0,0,1,0,0,0,1,0,1,1,1,0,0,0,1,0,0,0,0,
    0,1,0,0,0,0,0,1,0,0,0,0,1,0,1,1,1,0,0,0,0,1,0,0,0,0,0,0,1,0,0,0,
    0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,1,1,0,1,0,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0
};

template<class Host> unsigned msaa_quality(Host &host, unsigned fmt, unsigned count, unsigned flags) {
    if (flags || fmt >= 192 || count == 0 || count > 32) return 0;
    switch (fmt) {
    case 1: case 5: case 9: case 15: case 19: case 23: case 27: case 33:
    case 39: case 44: case 48: case 53: case 60: case 90: case 92: break;
    default: if (never_msaa[fmt]) return count == 1 ? 1 : 0;
    }
    unsigned n = 0;
    if (!host.quality(fmt, count, n)) n = 0;
    unsigned depth = 0;
    switch (fmt) {
    case 19: depth = 20; break;
    case 39: depth = 40; break;
    case 44: depth = 45; break;
    case 53: depth = 55; break;
    }
    if (depth) {
        unsigned d = 0;
        if (host.quality(depth, count, d) && d > n) n = d;
    }
    return n;
}

template<class Host> unsigned format_support(Host &host, unsigned fmt) {
    if (fmt >= 192) return 0;
    unsigned a = 0, b = 0;
    if (!host.format(fmt, a, b)) return fmt == 89 ? 0x80000000u : 0;
    unsigned caps = 0;
    if (a & SAMPLE) caps |= 0x1;
    if (a & RT) caps |= 0x2;
    if ((a & BLEND) && (a & RT)) caps |= 0x4;
    if (a & VERTEX) caps |= 0x100;
    if (a & MSLOAD) caps |= 0x10;
    if (b & STORE) caps |= 0x200;
    if ((b & LOGIC) && (a & RT)) caps |= 0x2000;
    if (b & LOAD) caps |= 0x20000;
    if (fmt == 20 || fmt == 40 || fmt == 45 || fmt == 55)
        caps &= ~(0x1u | 0x2u | 0x4u | 0x10u | 0x2000u);
    if (msaa_quality(host, fmt, 4, 0)) caps |= 0x8;
    return caps;
}
