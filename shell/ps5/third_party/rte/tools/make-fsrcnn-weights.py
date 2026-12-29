#!/usr/bin/env python3
# RTE - Runtime Texture Enhancement
# Copyright (C) 2026 Press5elect
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms (GPL-3.0 section 7(b)): keep the attribution "RTE by Press5elect"; see NOTICE.
#
# Writes src/fsrcnn_weights.inc, FSRCNN's weights as the library embeds them, from the trained
# models of Saafke/FSRCNN_Tensorflow (Apache-2.0, licenses/FSRCNN_Tensorflow-LICENSE.txt): the
# frozen TensorFlow graphs models/FSRCNN_x2.pb, _x3.pb and _x4.pb, read here with a small protobuf
# reader (no TensorFlow needed). The .inc is committed; it records the revision and each model's
# SHA-256. Run it only to change the models.
#
#   tools/make-fsrcnn-weights.py                 clones the repository at the revision below
#   tools/make-fsrcnn-weights.py <models folder>  a checkout's models/ (its files' SHA-256 checked)
#
# The network (FSRCNN(56, 12, 4), the sub-pixel variant these models are): on the luma Y in 0..1,
#   conv 5x5 1->56, PReLU; conv 1x1 56->12, PReLU; 4 x (conv 3x3 12->12, PReLU);
#   conv 1x1 12->56, PReLU; conv 1x1 56->s*s; depth-to-space (channel c -> row c / s, column c % s
#   of the s x s block); + one bias.
# Embedded per model (x2, x3, x4 in that order), each weight array output channel first, then input
# channel, then row, then column: W1 b1 a1, W2 b2 a2, W3..W6 with b and a, W7 b7 a7, W8, b8.
import hashlib
import os
import struct
import subprocess
import sys
import tempfile

REPO = "https://github.com/Saafke/FSRCNN_Tensorflow"
REVISION = "6a4812c4ef1c4f5947d79beafa32a05a6eb4a94d"
SHA256 = {
    2: "366b33f0084c7b3f2bf6724f0a2c77bca94fcec9d7b6d72389d330073b380d5c",
    3: "efd38655a815908c6c8954db6052f128e76a735f1de657894c477d0dc0b64481",
    4: "5c68d18db561aed8ead4ffedf1b897ea615baaf60ebf6c35f8e641f8fa4a21bf",
}
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "fsrcnn_weights.inc")


def varint(b, i):
    r = s = 0
    while True:
        c = b[i]
        i += 1
        r |= (c & 0x7F) << s
        s += 7
        if c < 0x80:
            return r, i


def fields(b):
    i = 0
    while i < len(b):
        k, i = varint(b, i)
        f, t = k >> 3, k & 7
        if t == 0:
            v, i = varint(b, i)
        elif t == 1:
            v = b[i:i + 8]
            i += 8
        elif t == 5:
            v = b[i:i + 4]
            i += 4
        elif t == 2:
            n, i = varint(b, i)
            v = b[i:i + n]
            i += n
        else:
            raise ValueError("wire type %d" % t)
        yield f, t, v


def constants(graph):
    """name -> (shape, floats) of every float Const node of a GraphDef"""
    out = {}
    for f, _, node in fields(graph):
        if f != 1:
            continue
        name = op = None
        value = None
        for f2, _, v in fields(node):
            if f2 == 1:
                name = v.decode()
            elif f2 == 2:
                op = v.decode()
            elif f2 == 5:
                kv = {a: c for a, _, c in fields(v)}
                if kv.get(1) == b"value":
                    value = kv.get(2)
        if op != "Const" or value is None:
            continue
        tensor = [c for f3, _, c in fields(value) if f3 == 8]
        if not tensor:
            continue
        shape, vals, dtype = [], [], None
        for f4, t4, c in fields(tensor[0]):
            if f4 == 1:
                dtype = c
            elif f4 == 2:
                for f5, _, d in fields(c):
                    if f5 == 2:
                        shape.append({a: b for a, _, b in fields(d)}.get(1, 0))
            elif f4 == 4:
                vals += struct.unpack("<%df" % (len(c) // 4), c)
            elif f4 == 5:
                vals += [struct.unpack("<f", c)[0]] if t4 == 5 else list(struct.unpack("<%df" % (len(c) // 4), c))
        if dtype == 1:          # DT_FLOAT
            out[name] = (shape, vals)
    return out


def hwio_to_oihw(shape, vals):
    kh, kw, ci, co = shape
    o = []
    for oc in range(co):
        for ic in range(ci):
            for y in range(kh):
                for x in range(kw):
                    o.append(vals[((y * kw + x) * ci + ic) * co + oc])
    return o


def model(path, s):
    c = constants(open(path, "rb").read())
    out = []

    def take(name, shape):
        sh, v = c[name]
        if sh != shape:
            raise SystemExit("%s: %s is %s, not %s" % (path, name, sh, shape))
        return v

    layers = [("f1", [5, 5, 1, 56], 56), ("f2", [1, 1, 56, 12], 12)] + \
             [("f%d" % k, [3, 3, 12, 12], 12) for k in range(3, 7)] + [("f7", [1, 1, 12, 56], 56)]
    for k, (f, shape, n) in enumerate(layers, 1):
        out += hwio_to_oihw(shape, take(f, shape))
        out += take("b%d" % k, [n])
        out += take("alpha%d" % k, [n])
    out += hwio_to_oihw([1, 1, 56, s * s], take("f8", [1, 1, 56, s * s]))
    out += take("b8", [1])
    # the PReLU's 0.5 (alpha * (x - |x|) * 0.5 = alpha * min(x, 0)): every mul_*/y must be 0.5
    halves = [v for n, (_, v) in c.items() if n.startswith("mul_") and n.endswith("/y")]
    if len(halves) != 7 or any(v != [0.5] for v in halves):
        raise SystemExit("%s: the PReLU's constants are not 0.5: %s" % (path, halves))
    return out


def main():
    if len(sys.argv) > 1:
        models = sys.argv[1]
        tmp = None
    else:
        tmp = tempfile.mkdtemp()
        subprocess.run(["git", "clone", "-q", REPO, tmp + "/r"], check=True)
        subprocess.run(["git", "-C", tmp + "/r", "checkout", "-q", REVISION], check=True)
        models = tmp + "/r/models"
    blocks, sums = [], {}
    for s in (2, 3, 4):
        p = os.path.join(models, "FSRCNN_x%d.pb" % s)
        sums[s] = hashlib.sha256(open(p, "rb").read()).hexdigest()
        if SHA256[s] and SHA256[s] != sums[s]:
            raise SystemExit("%s: SHA-256 %s, not %s" % (p, sums[s], SHA256[s]))
        blocks.append(model(p, s))
    with open(OUT, "w") as o:
        o.write("/* Generated by tools/make-fsrcnn-weights.py: do not edit.\n")
        o.write(" * FSRCNN's trained weights, from Saafke/FSRCNN_Tensorflow %s (Apache-2.0,\n" % REVISION[:12])
        o.write(" * licenses/FSRCNN_Tensorflow-LICENSE.txt; NOTICE), models/FSRCNN_x2.pb, _x3.pb, _x4.pb:\n")
        for s in (2, 3, 4):
            o.write(" *   x%d sha256 %s, %d floats\n" % (s, sums[s], len(blocks[s - 2])))
        o.write(" * The layout: tools/make-fsrcnn-weights.py. */\n")
        total = sum(len(b) for b in blocks)
        o.write("static const float rte_fsrcnn_weights[%d] = {\n" % total)
        flat = [v for b in blocks for v in b]
        for i in range(0, len(flat), 6):
            o.write("    " + " ".join(float.hex(v) + "f," for v in flat[i:i + 6]) + "\n")
        o.write("};\n")
    print("make-fsrcnn-weights: %s (%d floats)" % (os.path.relpath(OUT, ROOT), total))
    if tmp:
        subprocess.run(["rm", "-rf", tmp])


if __name__ == "__main__":
    main()
