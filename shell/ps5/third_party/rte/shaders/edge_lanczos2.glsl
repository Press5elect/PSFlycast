/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * filter taken from OGBox's tex/texup_glsl.h; see NOTICE.
 *
 * OGBox's edge-directed Lanczos-2 (tex/texup_glsl.h up(), the arithmetic unchanged), shared by
 * edge_lanczos2.comp and fsrcnn_merge.comp: the source is the sampler RTE_EDGE_SRC, its size and
 * addressing rte_common.glsl's (p.srcW, p.srcH, p.wrap), the factor p.f.
 */
vec4 raw(ivec2 q)
{
    return texelFetch(RTE_EDGE_SRC, rte_addr(q), 0);
}

float lz(float r)
{
    if (r >= 2.0) return 0.0;
    if (r < 1.0e-4) return 1.0;
    float x = 3.14159265 * r;
    return 2.0 * sin(x) * sin(0.5 * x) / (x * x);
}

/* the premultiplied result r and the nearest source texel's colour cn */
vec4 up_pm(ivec2 op, out vec3 cn)
{
    vec2 sp = (vec2(op) + 0.5) / float(p.f) - 0.5;
    vec2 b = floor(sp), fr = sp - b;
    ivec2 ib = ivec2(b);
    vec4 c[16], pm[16];
    float l[16];
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            int k = j * 4 + i;
            c[k] = raw(ib + ivec2(i - 1, j - 1));
            pm[k] = vec4(c[k].rgb * c[k].a, c[k].a);
            l[k] = 0.5 * (dot(pm[k].rgb, vec3(0.299, 0.587, 0.114)) + pm[k].a);
        }
    }
    float sxx = 0.0, syy = 0.0, sxy = 0.0;
    for (int k = 0; k < 4; k++) {
        int i = 1 + (k & 1), j = 1 + (k >> 1);
        float gx = 0.5 * (l[j * 4 + i + 1] - l[j * 4 + i - 1]);
        float gy = 0.5 * (l[(j + 1) * 4 + i] - l[(j - 1) * 4 + i]);
        float wk = ((k & 1) != 0 ? fr.x : 1.0 - fr.x) * ((k >> 1) != 0 ? fr.y : 1.0 - fr.y);
        sxx += wk * gx * gx;
        syy += wk * gy * gy;
        sxy += wk * gx * gy;
    }
    float tr = sxx + syy, d = sqrt((sxx - syy) * (sxx - syy) + 4.0 * sxy * sxy);
    float l1 = 0.5 * (tr + d);
    vec2 n = sxx >= syy ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    if (abs(sxy) > 1.0e-8)
        n = normalize(vec2(sxy, l1 - sxx));
    float a = tr > 1.0e-8 ? d / tr : 0.0;
    a = a * a * smoothstep(0.0, 0.002, tr);
    float sv = 1.0 / (1.0 + a);
    vec4 acc = vec4(0.0);
    float ws = 0.0;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            vec2 dd = vec2(float(i - 1), float(j - 1)) - fr;
            float u = dot(dd, n), v = dot(dd, vec2(-n.y, n.x)) * sv;
            float wt = lz(sqrt(u * u + v * v));
            acc += wt * pm[j * 4 + i];
            ws += wt;
        }
    }
    vec4 mn = min(min(pm[5], pm[6]), min(pm[9], pm[10]));
    vec4 mx = max(max(pm[5], pm[6]), max(pm[9], pm[10]));
    vec4 bl = mix(mix(pm[5], pm[6], fr.x), mix(pm[9], pm[10], fr.x), fr.y);
    vec4 r = clamp(ws > 1.0e-4 ? acc / ws : bl, mn, mx);
    int near = (fr.y >= 0.5 ? 9 : 5) + (fr.x >= 0.5 ? 1 : 0);
    cn = c[near].rgb;
    return r;
}

/* the texel as up() gives it: unpremultiplied, a transparent one keeps cn */
vec4 up_store(vec4 r, vec3 cn)
{
    return r.a > 1.0 / 512.0 ? vec4(min(r.rgb / r.a, vec3(1.0)), r.a) : vec4(cn, r.a);
}

vec4 up(ivec2 op)
{
    vec3 cn;
    vec4 r = up_pm(op, cn);
    return up_store(r, cn);
}

