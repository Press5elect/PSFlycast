/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * readings taken from OGBox's tex/texup.h; see NOTICE.
 */
#include "rte/config.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace rte {

namespace {

/* A whole decimal number, nothing after it */
bool read_u64(const char *s, std::uint64_t *out)
{
    if (!s || !*s || *s == '-' || *s == '+') {
        return false;
    }
    char *end = nullptr;
    errno = 0;
    const unsigned long long v = std::strtoull(s, &end, 10);
    if (errno || !end || *end) {
        return false;
    }
    *out = v;
    return true;
}

bool read_bool(const char *s, bool *out)
{
    if (!s) {
        return false;
    }
    if (!std::strcmp(s, "1") || !std::strcmp(s, "on") || !std::strcmp(s, "true")) {
        *out = true;
        return true;
    }
    if (!std::strcmp(s, "0") || !std::strcmp(s, "off") || !std::strcmp(s, "false")) {
        *out = false;
        return true;
    }
    return false;
}

} // namespace

unsigned parse_factor(const char *s)
{
    const int v = s ? std::atoi(s) : 0;     /* (hle_texup_parse reads it with atoi) */
    return v == 2 || v == 4 || v == 6 ? static_cast<unsigned>(v) : 0u;
}

std::uint64_t parse_budget_mib(const char *s, std::uint64_t fallback)
{
    const long v = s ? std::atol(s) : 0;    /* (hle_texup_budget reads it with atol) */
    return v >= 64 && v <= 4096 ? static_cast<std::uint64_t>(v) << 20 : fallback;
}

bool config_valid(const Config &c)
{
    return (c.factor == 0 || c.factor == 2 || c.factor == 4 || c.factor == 6) && c.budget >= (64ull << 20) &&
           c.budget <= (4096ull << 20) && c.minSide >= 1 && c.maxSide >= 2 * c.minSide &&
           c.maxSide <= 16384 && c.recentFrames >= 1 && c.entries >= 1 && c.entries <= 65536 &&
           c.frameJobs >= 1 && c.framePx >= 1 && c.sharpnessStops >= 0.0f && c.sharpnessStops <= 8.0f &&
           c.spreadMs >= 0.5f && c.spreadMs <= 8.0f;
}

bool config_set(Config &c, const char *name, const char *value)
{
    if (!name || !value) {
        return false;
    }
    Config n = c;
    std::uint64_t u = 0;
    bool b = false;
    if (!std::strcmp(name, "factor")) {
        if (!read_u64(value, &u) || (u != 0 && u != 2 && u != 4 && u != 6)) {
            return false;
        }
        n.factor = static_cast<unsigned>(u);
    } else if (!std::strcmp(name, "keep_block_format")) {
        if (!read_bool(value, &b)) {
            return false;
        }
        n.keepBlockFormat = b;
    } else if (!std::strcmp(name, "adaptive")) {
        if (!read_bool(value, &b)) {
            return false;
        }
        n.adaptive = b;
    } else if (!std::strcmp(name, "spread")) {
        if (!read_bool(value, &b)) {
            return false;
        }
        n.spread = b;
    } else if (!std::strcmp(name, "spread_ms")) {
        char *end = nullptr;
        const float v = std::strtof(value, &end);
        if (end == value || *end || !(v >= 0.5f && v <= 8.0f)) {
            return false;
        }
        n.spreadMs = v;
    } else if (!std::strcmp(name, "budget_mib")) {
        if (!read_u64(value, &u) || u < 64 || u > 4096) {
            return false;
        }
        n.budget = u << 20;
    } else if (!std::strcmp(name, "algo")) {
        if (!std::strcmp(value, "edge-lanczos2")) {
            n.algo = Algo::EdgeLanczos2;
        } else if (!std::strcmp(value, "lanczos3")) {
            n.algo = Algo::Lanczos3;
        } else if (!std::strcmp(value, "easu")) {
            n.algo = Algo::Easu;
        } else if (!std::strcmp(value, "easu-rcas")) {
            n.algo = Algo::EasuRcas;
        } else if (!std::strcmp(value, "fsrcnn")) {
            n.algo = Algo::Fsrcnn;
        } else if (!std::strcmp(value, "esr")) {
            n.algo = Algo::Esr;
        } else if (!std::strcmp(value, "xbrz")) {
            n.algo = Algo::Xbrz;
        } else {
            return false;
        }
    } else if (!std::strcmp(name, "sharpness_stops")) {
        char *end = nullptr;
        const float v = std::strtof(value, &end);
        if (end == value || *end || !(v >= 0.0f && v <= 8.0f)) {
            return false;
        }
        n.sharpnessStops = v;
    } else {
        struct Field {
            const char *name;
            std::uint64_t lo, hi;
            int which;
        };
        static const Field fields[] = {
            { "stable_frames", 0, 100000, 0 }, { "recent_frames", 1, 1000, 1 },
            { "entries", 1, 65536, 2 },        { "frame_px", 1, 1ull << 32, 3 },
            { "frame_jobs", 1, 65536, 4 },     { "min_side", 1, 8192, 5 },
            { "max_side", 2, 16384, 6 },
        };
        const Field *f = nullptr;
        for (const Field &x : fields) {
            if (!std::strcmp(name, x.name)) {
                f = &x;
            }
        }
        if (!f || !read_u64(value, &u) || u < f->lo || u > f->hi) {
            return false;
        }
        switch (f->which) {
        case 0: n.stableFrames = static_cast<std::uint32_t>(u); break;
        case 1: n.recentFrames = static_cast<std::uint32_t>(u); break;
        case 2: n.entries = static_cast<std::uint32_t>(u); break;
        case 3: n.framePx = u; break;
        case 4: n.frameJobs = static_cast<std::uint32_t>(u); break;
        case 5: n.minSide = static_cast<std::uint32_t>(u); break;
        default: n.maxSide = static_cast<std::uint32_t>(u); break;
        }
    }
    if (!config_valid(n)) {
        return false;
    }
    c = n;
    return true;
}

} // namespace rte
