#!/usr/bin/env python3
# RTE - Runtime Texture Enhancement
# Copyright (C) 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
#
# Writes src/esr_weights.inc, the weights of Real-ESRGAN's compact model realesr-general-x4v3
# (xinntao/Real-ESRGAN, BSD-3-Clause, licenses/Real-ESRGAN-LICENSE.txt) as the library embeds them:
# half-precision pairs in 32-bit words, in the order the shaders read them, base64 in the source.
# The .pth (a PyTorch zip) is read by a restricted unpickler that builds arrays and nothing else
# (no PyTorch needed; numpy is). The .inc is committed with the file's SHA-256. Run it only to
# change the model.
#
#   tools/make-esr-weights.py                download the release file below (its SHA-256 checked)
#   tools/make-esr-weights.py <file.pth>     a copy of it (checked the same)
#
# The network (SRVGGNetCompact(3, 3, 64, 32, 4, prelu)), on premultiplied RGB in 0..1:
#   conv 3x3 3->64, PReLU; 32 x (conv 3x3 64->64, PReLU); conv 3x3 64->48; pixel shuffle (channel
#   c*16 + i*4 + j -> colour c at row 4y + i, column 4x + j); + the input, each texel repeated 4 x 4.
# The words (rte/reference.h kEsr*): layer 0 at 0: W[tap][in 3][out pair 32], B[32], A[32];
# body layer k (1..32) at kEsrL0Words + (k-1) kEsrLayerWords: W[tap][in 64][out pair 32], B, A;
# the last at kEsrLastAt: W[tap][in 64][out pair 24], B[24]. tap = ky*3 + kx; a pair's low half is
# the even output channel.
import base64
import collections
import hashlib
import os
import pickle
import sys
import tempfile
import urllib.request
import zipfile

import numpy as np

URL = "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesr-general-x4v3.pth"
SHA256 = "8dc7edb9ac80ccdc30c3a5dca6616509367f05fbc184ad95b731f05bece96292"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "esr_weights.inc")
FEAT, BODY, SCALE = 64, 32, 4

_DT = {"FloatStorage": np.float32, "HalfStorage": np.float16}


def load_pth(path):
    """The state dict of a PyTorch zip file, as numpy arrays (only tensors and dicts allowed)."""
    z = zipfile.ZipFile(path)
    root = z.namelist()[0].split("/")[0]

    def rebuild(storage, offset, size, stride, *rest):
        return np.lib.stride_tricks.as_strided(storage[offset:], shape=tuple(size),
                                               strides=tuple(s * storage.itemsize for s in stride)).copy()

    class U(pickle.Unpickler):
        def find_class(self, mod, name):
            if mod == "collections" and name == "OrderedDict":
                return collections.OrderedDict
            if mod == "torch._utils" and name == "_rebuild_tensor_v2":
                return rebuild
            if mod == "torch" and name in _DT:
                return name
            raise pickle.UnpicklingError("refused: %s.%s" % (mod, name))

        def persistent_load(self, pid):
            _, kind, key, _loc, _n = pid
            return np.frombuffer(z.read("%s/data/%s" % (root, key)), dtype=_DT[kind])

    d = U(z.open(root + "/data.pkl")).load()
    return d.get("params", d)


def layers(sd):
    """[(W out x in x 3 x 3, b, a or None)] for the 34 convolutions, in order."""
    out, i = [], 0
    while "body.%d.weight" % i in sd:
        w, b = sd["body.%d.weight" % i], sd["body.%d.bias" % i]
        a = sd.get("body.%d.weight" % (i + 1)) if w.ndim == 4 else None
        if a is not None and a.ndim != 1:
            a = None
        out.append((w.astype(np.float32), b.astype(np.float32), None if a is None else a.astype(np.float32)))
        i += 2 if a is not None else 1
    return out


def pairs(v):
    """Half-precision pairs of v (even length) as 32-bit words, the even element low."""
    h = np.asarray(v, np.float32).astype(np.float16).view(np.uint16).astype(np.uint32)
    return h[0::2] | (h[1::2] << 16)


def words(ls):
    assert len(ls) == BODY + 2
    out = []
    for k, (w, b, a) in enumerate(ls):
        o, i = w.shape[0], w.shape[1]
        assert w.shape[2:] == (3, 3) and (k == 0) == (i == 3) and (o == 3 * SCALE * SCALE) == (k == BODY + 1)
        t = w.transpose(2, 3, 1, 0).reshape(9, i, o)        # [tap][in][out]
        out.append(pairs(t.reshape(-1)))
        out.append(pairs(b))
        if a is not None:
            out.append(pairs(a))
    return np.concatenate(out).astype("<u4")


def main():
    if len(sys.argv) > 1:
        path = sys.argv[1]
    else:
        path = os.path.join(tempfile.mkdtemp(), "realesr-general-x4v3.pth")
        urllib.request.urlretrieve(URL, path)
    digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
    if digest != SHA256:
        sys.exit("make-esr-weights: %s has SHA-256 %s, not %s" % (path, digest, SHA256))
    ls = layers(load_pth(path))
    w = words(ls)
    l0 = 9 * 3 * 32 + 64
    lw = 9 * 64 * 32 + 64
    assert len(w) == l0 + BODY * lw + 9 * 64 * 24 + 24, len(w)
    b64 = base64.b64encode(w.tobytes()).decode()
    lines = ['    "%s"' % b64[i:i + 100] for i in range(0, len(b64), 100)]
    with open(OUT, "w", newline="\n") as f:
        f.write("/* Generated by tools/make-esr-weights.py: do not edit.\n"
                " * Real-ESRGAN's realesr-general-x4v3 (xinntao/Real-ESRGAN v0.2.5.0, BSD-3-Clause,\n"
                " * licenses/Real-ESRGAN-LICENSE.txt; NOTICE), sha256 %s,\n"
                " * %d parameters as %d words of half-precision pairs, base64 (the layout:\n"
                " * tools/make-esr-weights.py). */\n" % (SHA256, sum(x[0].size + x[1].size + (0 if x[2] is None else x[2].size) for x in ls), len(w)))
        f.write("static const unsigned rte_esr_words_count = %du;\n" % len(w))
        f.write("static const char rte_esr_base64[] =\n%s;\n" % "\n".join(lines))
    print("make-esr-weights: %s, %d words" % (OUT, len(w)))


if __name__ == "__main__":
    main()
