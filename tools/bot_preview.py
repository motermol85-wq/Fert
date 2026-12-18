#!/usr/bin/env python3
"""Rasterise bot_dump output: side and front views with a z-buffer. usage: bot_preview.py out.png dump1 dump2 ..."""
import sys
import numpy as np
from PIL import Image

def load(path):
    boxes = []
    gun = None
    for line in open(path):
        t = line.split()
        if t[0] == "GUN":
            gun = list(map(float, t[1:]))
            continue
        v = list(map(float, t[:18]))
        boxes.append((np.array(v[0:3]), np.array(v[3:6]), [np.array(v[6:9]), np.array(v[9:12]), np.array(v[12:15])], np.array(v[15:18])))
    return boxes, gun

def faces(c, h, ax):
    out = []
    for i in range(3):
        for s in (-1, 1):
            n = ax[i] * s
            u = ax[(i + 1) % 3] * h[(i + 1) % 3]
            v = ax[(i + 2) % 3] * h[(i + 2) % 3]
            cc = c + n * h[i]
            out.append((cc, u, v, n))
    return out

def render(boxes, gun, view, W=360, H=520):
    img = np.full((H, W, 3), 225, np.uint8)
    zb = np.full((H, W), 1e9)
    # side: screen x = z, depth = x. front: screen x = -x (facing viewer), depth = -z
    sc = 270.0
    ox, oy = W / 2, H - 25
    L = np.array([0.3, 0.8, 0.5]); L /= np.linalg.norm(L)
    def proj(p):
        if view == "side":
            return ox + p[2] * sc, oy - p[1] * sc, p[0]
        return ox - p[0] * sc, oy - p[1] * sc, -p[2]
    for c, h, ax, col in boxes:
        for cc, u, v, n in faces(c, h, ax):
            corners = [cc + u + v, cc - u + v, cc - u - v, cc + u - v]
            P = [proj(q) for q in corners]
            lit = 0.5 + 0.5 * max(0.0, float(np.dot(n, L)))
            color = np.clip(col * lit * 255, 0, 255).astype(np.uint8)
            for tri in ((0, 1, 2), (0, 2, 3)):
                xs = np.array([P[i][0] for i in tri]); ys = np.array([P[i][1] for i in tri]); zs = np.array([P[i][2] for i in tri])
                x0, x1 = int(max(0, xs.min())), int(min(W - 1, xs.max() + 1)); y0, y1 = int(max(0, ys.min())), int(min(H - 1, ys.max() + 1))
                den = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
                if abs(den) < 1e-9 or x1 < x0 or y1 < y0: continue
                gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
                w0 = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / den
                w1 = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / den
                w2 = 1 - w0 - w1
                ins = (w0 >= -0.01) & (w1 >= -0.01) & (w2 >= -0.01)
                z = w0 * zs[0] + w1 * zs[1] + w2 * zs[2]
                sub = zb[y0:y1 + 1, x0:x1 + 1]
                ok = ins & (z < sub)
                sub[ok] = z[ok]
                img[y0:y1 + 1, x0:x1 + 1][ok] = color
    if gun:
        gx, gy, _ = proj(np.array(gun[:3])); 
        img[int(gy) - 3:int(gy) + 3, int(gx) - 3:int(gx) + 3] = (255, 0, 0)
        # barrel direction
        d = np.array(gun[3:6])
        for k in range(0, 40):
            q = np.array(gun[:3]) + d * k * 0.012
            px, py, _ = proj(q)
            if 0 <= int(py) < H and 0 <= int(px) < W: img[int(py), int(px)] = (255, 0, 0)
    return img

if __name__ == "__main__":
    tiles = []
    for p in sys.argv[2:]:
        boxes, gun = load(p)
        tiles.append(np.vstack([render(boxes, gun, "side"), render(boxes, gun, "front")]))
    Image.fromarray(np.hstack(tiles)).save(sys.argv[1])
