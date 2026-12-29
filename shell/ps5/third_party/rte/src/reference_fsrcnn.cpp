/*
 * RTE - Runtime Texture Enhancement
 * Copyright (C) 2026 Press5elect
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
 * Additional terms (GPL-3.0 section 7(b)): keep the attribution "OGBox by Press5elect" for the
 * edge-directed filter taken from OGBox's tex/texup.h; see NOTICE.
 *
 * FSRCNN's CPU reference (rte/reference.h). The weights are Saafke/FSRCNN_Tensorflow's trained
 * models (Apache-2.0, licenses/FSRCNN_Tensorflow-LICENSE.txt), embedded by
 * tools/make-fsrcnn-weights.py. The arithmetic is the shader's (shaders/fsrcnn.comp): each sum
 * starts from its bias and adds the terms input channel first, then row, then column. Built with
 * -ffp-contract=off (CMakeLists.txt), so it rounds as written; a GPU's fused multiply-adds move a
 * result by a little, and the GPU test allows a measured tolerance.
 */
#include "rte/reference.h"
#include "reference_internal.h"

#include <cmath>
#include <cstddef>
#include <vector>

namespace rte {

namespace {

#include "fsrcnn_weights.inc"

int addr(int x, int n, bool wrap)
{
    if (wrap) {
        return ((x % n) + n) % n;
    }
    return x < 0 ? 0 : x >= n ? n - 1 : x;
}

float prelu(float x, float a)
{
    return x > 0.0f ? x : a * x;
}

} // namespace

std::size_t fsrcnn_floats(unsigned scale)
{
    return kFsrcnnShared + 56u * scale * scale + 1u;
}

std::size_t fsrcnn_offset(unsigned scale)
{
    std::size_t o = 0;
    for (unsigned s = 2; s < scale; s++) {
        o += fsrcnn_floats(s);
    }
    return o;
}

const float *fsrcnn_weights(std::size_t *count)
{
    static_assert(sizeof(rte_fsrcnn_weights) / sizeof(float) == 3 * kFsrcnnShared + 56u * (4 + 9 + 16) + 3,
                  "three models: x2, x3, x4");
    if (count) {
        *count = sizeof(rte_fsrcnn_weights) / sizeof(float);
    }
    return rte_fsrcnn_weights;
}

void fsrcnn_flat(unsigned scale, float v, float *out)
{
    /* a flat input gives every layer a flat result: each convolution is its bias plus the level
     * times the sum of its weights over the kernel, input channel by input channel */
    const float *m = rte_fsrcnn_weights + fsrcnn_offset(scale);
    const float *w1 = m, *b1 = w1 + 56 * 25, *a1 = b1 + 56;
    float x[56], t[56];
    for (int o = 0; o < 56; o++) {
        float acc = b1[o];
        for (int k = 0; k < 25; k++) {
            acc += w1[o * 25 + k] * v;
        }
        x[o] = prelu(acc, a1[o]);
    }
    const float *w2 = a1 + 56, *b2 = w2 + 12 * 56, *a2 = b2 + 12;
    for (int o = 0; o < 12; o++) {
        float acc = b2[o];
        for (int c = 0; c < 56; c++) {
            acc += w2[o * 56 + c] * x[c];
        }
        t[o] = prelu(acc, a2[o]);
    }
    const float *wl = a2 + 12;
    for (int l = 0; l < 4; l++) {
        const float *wk = wl, *bk = wk + 12 * 12 * 9, *ak = bk + 12;
        for (int o = 0; o < 12; o++) {
            float acc = bk[o];
            for (int c = 0; c < 12; c++) {
                for (int k = 0; k < 9; k++) {
                    acc += wk[(o * 12 + c) * 9 + k] * t[c];
                }
            }
            x[o] = prelu(acc, ak[o]);
        }
        for (int o = 0; o < 12; o++) {
            t[o] = x[o];
        }
        wl = ak + 12;
    }
    const float *w7 = wl, *b7 = w7 + 56 * 12, *a7 = b7 + 56, *w8 = a7 + 56, *b8 = w8 + 56 * scale * scale;
    for (int o = 0; o < 56; o++) {
        float acc = b7[o];
        for (int c = 0; c < 12; c++) {
            acc += w7[o * 12 + c] * t[c];
        }
        x[o] = prelu(acc, a7[o]);
    }
    for (unsigned o = 0; o < scale * scale; o++) {
        float acc = 0.0f;
        for (int c = 0; c < 56; c++) {
            acc += w8[o * 56 + c] * x[c];
        }
        out[o] = acc + b8[0];
    }
}

std::vector<float> fsrcnn_level_table(unsigned scale)
{
    const unsigned n = scale * scale;
    std::vector<float> t((std::size_t)(kFsrcnnLevels + 1) * n);
    for (unsigned k = 0; k <= kFsrcnnLevels; k++) {
        const float v = (float)k / (float)kFsrcnnLevels;
        fsrcnn_flat(scale, v, &t[(std::size_t)k * n]);
        for (unsigned o = 0; o < n; o++) {
            t[(std::size_t)k * n + o] -= v;
        }
    }
    return t;
}

float fsrcnn_level_error(const float *table, unsigned scale, float v, unsigned phase)
{
    const float u = (v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v) * (float)kFsrcnnLevels;
    const unsigned k = u >= (float)kFsrcnnLevels ? kFsrcnnLevels - 1 : (unsigned)u;
    const float fr = u - (float)k, *e = table + (std::size_t)k * scale * scale + phase;
    return e[0] + (e[scale * scale] - e[0]) * fr;
}

void fsrcnn_luma(const float *y, std::uint32_t w, std::uint32_t h, unsigned scale, unsigned wrap, float *out,
                 bool level)
{
    const std::vector<float> table = level ? fsrcnn_level_table(scale) : std::vector<float>();
    const float *m = rte_fsrcnn_weights + fsrcnn_offset(scale);
    const int R = (int)kFsrcnnReach, W = (int)w, H = (int)h;
    /* the input, R texels past each edge as the source's addressing gives them */
    const int pw = W + 2 * R, ph = H + 2 * R;
    std::vector<float> in((std::size_t)pw * ph);
    for (int j = 0; j < ph; j++) {
        for (int i = 0; i < pw; i++) {
            in[(std::size_t)j * pw + i] =
                y[(std::size_t)addr(j - R, H, (wrap & 2) != 0) * w + (std::size_t)addr(i - R, W, (wrap & 1) != 0)];
        }
    }
    /* layers 1 and 2 at every texel 4 past the edges: 5 x 5 to 56 features, 1 x 1 to 12 */
    const float *w1 = m, *b1 = w1 + 56 * 25, *a1 = b1 + 56;
    const float *w2 = a1 + 56, *b2 = w2 + 12 * 56, *a2 = b2 + 12;
    int cw = W + 8, chh = H + 8;
    std::vector<float> cur((std::size_t)cw * chh * 12), nxt;
    for (int j = 0; j < chh; j++) {
        for (int i = 0; i < cw; i++) {
            float f1[56];
            for (int o = 0; o < 56; o++) {
                float acc = b1[o];
                for (int ky = 0; ky < 5; ky++) {
                    for (int kx = 0; kx < 5; kx++) {
                        acc += w1[o * 25 + ky * 5 + kx] * in[(std::size_t)(j + ky) * pw + (i + kx)];
                    }
                }
                f1[o] = prelu(acc, a1[o]);
            }
            for (int o = 0; o < 12; o++) {
                float acc = b2[o];
                for (int c = 0; c < 56; c++) {
                    acc += w2[o * 56 + c] * f1[c];
                }
                cur[((std::size_t)j * cw + i) * 12 + o] = prelu(acc, a2[o]);
            }
        }
    }
    /* layers 3 to 6: 3 x 3, 12 to 12, each a texel less past the edges */
    const float *wl = a2 + 12;
    for (int l = 0; l < 4; l++) {
        const float *wk = wl, *bk = wk + 12 * 12 * 9, *ak = bk + 12;
        const int nw = cw - 2, nh = chh - 2;
        nxt.assign((std::size_t)nw * nh * 12, 0.0f);
        for (int j = 0; j < nh; j++) {
            for (int i = 0; i < nw; i++) {
                for (int o = 0; o < 12; o++) {
                    float acc = bk[o];
                    for (int c = 0; c < 12; c++) {
                        for (int ky = 0; ky < 3; ky++) {
                            for (int kx = 0; kx < 3; kx++) {
                                acc += wk[(o * 12 + c) * 9 + ky * 3 + kx] *
                                       cur[((std::size_t)(j + ky) * cw + (i + kx)) * 12 + c];
                            }
                        }
                    }
                    nxt[((std::size_t)j * nw + i) * 12 + o] = prelu(acc, ak[o]);
                }
            }
        }
        cur.swap(nxt);
        cw = nw;
        chh = nh;
        wl = ak + 12;
    }
    /* layer 7, 1 x 1 to 56 features, and layer 8, 1 x 1 to scale^2 outputs, each a texel of the
     * scale x scale block (output c: row c / scale, column c % scale), plus the one bias */
    const float *w7 = wl, *b7 = w7 + 56 * 12, *a7 = b7 + 56, *w8 = a7 + 56, *b8 = w8 + 56 * scale * scale;
    const std::size_t ow = (std::size_t)w * scale;
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const float *x = &cur[((std::size_t)j * W + i) * 12];
            float f7[56];
            for (int o = 0; o < 56; o++) {
                float acc = b7[o];
                for (int c = 0; c < 12; c++) {
                    acc += w7[o * 12 + c] * x[c];
                }
                f7[o] = prelu(acc, a7[o]);
            }
            for (unsigned o = 0; o < scale * scale; o++) {
                float acc = 0.0f;
                for (int c = 0; c < 56; c++) {
                    acc += w8[o * 56 + c] * f7[c];
                }
                float v = acc + b8[0];
                if (level) {            /* RTE's flat-field level correction (rte/reference.h) */
                    v -= fsrcnn_level_error(table.data(), scale, y[(std::size_t)j * w + i], o);
                }
                out[((std::size_t)j * scale + o / scale) * ow + (std::size_t)i * scale + o % scale] = v;
            }
        }
    }
}

void fsrcnn_premul_luma(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, float *y)
{
    for (std::size_t i = 0; i < (std::size_t)w * h; i++) {
        const std::uint8_t *s = src + 4 * i;
        const float a = s[3] / 255.0f;
        y[i] = 0.299f * (s[0] / 255.0f * a) + 0.587f * (s[1] / 255.0f * a) + 0.114f * (s[2] / 255.0f * a);
    }
}

void fsrcnn_merge(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap,
                  const float *ysr, std::uint8_t *dst)
{
    const std::size_t ow = (std::size_t)w * f;
    for (std::uint32_t oy = 0; oy < h * f; oy++) {
        for (std::uint32_t ox = 0; ox < w * f; ox++) {
            float r[4], cn[4];
            edge_lanczos2_texel(src, w, h, f, wrap, ox, oy, r, cn);
            /* the network's luma in place of the filter's: the same amount added to R, G and B
             * keeps the colour difference (the weights sum to 1), each kept within [0, alpha] */
            const float d = ysr[oy * ow + ox] - (0.299f * r[0] + 0.587f * r[1] + 0.114f * r[2]);
            for (int k = 0; k < 3; k++) {
                r[k] = std::fmin(std::fmax(r[k] + d, 0.0f), r[3]);
            }
            edge_lanczos2_store(r, cn, dst + 4 * (oy * ow + ox));
        }
    }
}

void fsrcnn(const std::uint8_t *src, std::uint32_t w, std::uint32_t h, unsigned f, unsigned wrap, std::uint8_t *dst)
{
    std::vector<float> y((std::size_t)w * h), ysr((std::size_t)w * h * f * f);
    fsrcnn_premul_luma(src, w, h, y.data());
    if (f == 6) {                       /* x2, then x3 on its result */
        std::vector<float> y2((std::size_t)w * h * 4);
        fsrcnn_luma(y.data(), w, h, 2, wrap, y2.data(), true);
        fsrcnn_luma(y2.data(), w * 2, h * 2, 3, wrap, ysr.data(), true);
    } else {
        fsrcnn_luma(y.data(), w, h, f, wrap, ysr.data(), true);
    }
    fsrcnn_merge(src, w, h, f, wrap, ysr.data(), dst);
}


std::vector<std::uint32_t> fsrcnn16_pack()
{
    std::vector<std::uint32_t> out;
    const float *all = fsrcnn_weights(nullptr);
    const auto pair = [&out](float lo, float hi) {
        out.push_back((std::uint32_t)half_from_float(lo) | (std::uint32_t)half_from_float(hi) << 16);
    };
    for (unsigned s = 2; s <= 4; s++) {
        const float *w = all + fsrcnn_offset(s);
        /* fsrcnn.comp's offsets */
        const float *w1 = w, *b1 = w1 + 56 * 25, *a1 = b1 + 56, *w2 = a1 + 56, *b2 = w2 + 12 * 56, *a2 = b2 + 12;
        for (unsigned op = 0; op < 28; op++) {
            for (unsigned k = 0; k < 25; k++) {
                pair(w1[(2 * op) * 25 + k], w1[(2 * op + 1) * 25 + k]);
            }
        }
        for (unsigned op = 0; op < 28; op++) {
            pair(b1[2 * op], b1[2 * op + 1]);
        }
        for (unsigned op = 0; op < 28; op++) {
            pair(a1[2 * op], a1[2 * op + 1]);
        }
        for (unsigned op = 0; op < 6; op++) {
            for (unsigned c = 0; c < 56; c++) {
                pair(w2[(2 * op) * 56 + c], w2[(2 * op + 1) * 56 + c]);
            }
        }
        for (unsigned op = 0; op < 6; op++) {
            pair(b2[2 * op], b2[2 * op + 1]);
        }
        for (unsigned op = 0; op < 6; op++) {
            pair(a2[2 * op], a2[2 * op + 1]);
        }
        const float *l3 = a2 + 12;
        for (unsigned L = 0; L < 4; L++) {
            const float *lw = l3 + L * (12 * 12 * 9 + 24), *lb = lw + 12 * 12 * 9, *la = lb + 12;
            for (unsigned op = 0; op < 6; op++) {
                for (unsigned c = 0; c < 12; c++) {
                    for (unsigned k = 0; k < 9; k++) {
                        pair(lw[((2 * op) * 12 + c) * 9 + k], lw[((2 * op + 1) * 12 + c) * 9 + k]);
                    }
                }
            }
            for (unsigned op = 0; op < 6; op++) {
                pair(lb[2 * op], lb[2 * op + 1]);
            }
            for (unsigned op = 0; op < 6; op++) {
                pair(la[2 * op], la[2 * op + 1]);
            }
        }
        const float *w7 = l3 + 4 * (12 * 12 * 9 + 24), *b7 = w7 + 56 * 12, *a7 = b7 + 56, *w8 = a7 + 56;
        for (unsigned op = 0; op < 28; op++) {
            for (unsigned c = 0; c < 12; c++) {
                pair(w7[(2 * op) * 12 + c], w7[(2 * op + 1) * 12 + c]);
            }
        }
        for (unsigned op = 0; op < 28; op++) {
            pair(b7[2 * op], b7[2 * op + 1]);
        }
        for (unsigned op = 0; op < 28; op++) {
            pair(a7[2 * op], a7[2 * op + 1]);
        }
        const unsigned n8 = s * s;
        for (unsigned op = 0; op < (n8 + 1) / 2; op++) {
            for (unsigned c = 0; c < 56; c++) {
                pair(w8[(2 * op) * 56 + c], 2 * op + 1 < n8 ? w8[(2 * op + 1) * 56 + c] : 0.0f);
            }
        }
    }
    return out;
}

} // namespace rte
