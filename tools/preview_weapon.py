#!/usr/bin/env python3
"""Software preview of .wmesh weapons: python3 tools/preview_weapon.py out.png id [id ...]
Flat-shaded side view with a z-buffer (no GPU needed). Used to eyeball the procedural models."""
import struct
import sys

import numpy as np
from PIL import Image


def load(path):
    d = open(path, "rb").read()
    nv, ni, ns = struct.unpack_from("<III", d, 4)
    off = 16
    cols = np.vstack([np.frombuffer(d, "<f4", 9, off).reshape(3, 3), [[0.03, 0.03, 0.03], [0.07, 0.13, 0.2], [0.8, 0.62, 0.26], [0.62, 0.06, 0.05], [0.72, 0.38, 0.22]]])
    off += 36
    v = np.frombuffer(d, "<f4", nv * 7, off).reshape(nv, 7)
    off += nv * 28
    idx = np.frombuffer(d, "<u4", ni, off).reshape(-1, 3)
    return v[:, :3], v[:, 3:6], v[:, 6].astype(int) % 8, idx, cols


def render(path, W=900, H=300, view="side"):
    p, n, m, idx, cols = load(path)
    # side view: screen x = z, screen y = -y ; 'top' view: x = z, y = x
    if view == "side":
        sx, sy, depth = p[:, 2], -p[:, 1], p[:, 0]
    else:
        sx, sy, depth = p[:, 2], -p[:, 0], -p[:, 1]
    x0, x1, y0, y1 = sx.min(), sx.max(), sy.min(), sy.max()
    scale = min((W - 40) / (x1 - x0), (H - 40) / (y1 - y0))
    px = (sx - x0) * scale + 20
    py = (sy - y0) * scale + 20
    img = np.full((H, W, 3), 235, np.uint8)
    zb = np.full((H, W), 1e9)
    L = np.array([0.35, 0.8, -0.5]) if view == "side" else np.array([0.2, 0.9, 0.4])
    L /= np.linalg.norm(L)
    for a, b, c in idx:
        xs = px[[a, b, c]]
        ys = py[[a, b, c]]
        xmin, xmax = int(max(0, xs.min())), int(min(W - 1, xs.max() + 1))
        ymin, ymax = int(max(0, ys.min())), int(min(H - 1, ys.max() + 1))
        if xmax < xmin or ymax < ymin:
            continue
        den = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
        if abs(den) < 1e-9:
            continue
        gx, gy = np.meshgrid(np.arange(xmin, xmax + 1), np.arange(ymin, ymax + 1))
        w0 = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / den
        w1 = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / den
        w2 = 1 - w0 - w1
        inside = (w0 >= -0.01) & (w1 >= -0.01) & (w2 >= -0.01)
        if not inside.any():
            continue
        z = w0 * depth[a] + w1 * depth[b] + w2 * depth[c]
        nn = (n[a] + n[b] + n[c])
        nn /= (np.linalg.norm(nn) + 1e-9)
        lit = 0.45 + 0.55 * max(0.0, float(np.dot(nn, L)))
        col = np.clip(cols[m[a]] * lit * 255, 0, 255)
        sub = zb[ymin:ymax + 1, xmin:xmax + 1]
        ok = inside & (z < sub)
        sub[ok] = z[ok]
        img[ymin:ymax + 1, xmin:xmax + 1][ok] = col.astype(np.uint8)
    return img


if __name__ == "__main__":
    out = sys.argv[1]
    ids = sys.argv[2:]
    rows = []
    for i in ids:
        rows.append(render(f"assets/runtime/weapons/{i}.wmesh"))
    Image.fromarray(np.vstack(rows)).save(out)
