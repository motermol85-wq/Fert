"""Tiny procedural mesh toolkit and glTF 2.0 (.glb) exporter. Pure Python + numpy.

Model space (glTF convention): +Y up, +Z is the direction the weapon points,
+X is the weapon's LEFT side (so the ejection port sits at -X). Units are metres.
The origin is the hand position on the pistol grip.

Every model has up to five materials, the first three named so the skin system can target them:
  metal   - steel parts (barrel, receiver, slide)
  body    - stock, grip, handguard (polymer or wood)
  accent  - sights, muzzle devices, magazine plates (gets the skin's accent colour)
  dark    - bores, slots and other recesses
  glass   - optic lenses

A Builder made with hi=True rounds every edge (viewmodel quality); hi=False keeps the plain
blocks and is used for the guns other characters carry.
Empty child nodes are exported as sockets: "muzzle" and "ejector".
"""
import json
import math
import struct

import numpy as np

MAT_ORDER = ["metal", "body", "accent", "dark", "glass", "brass", "shell", "copper"]
SKIN_MATS = 3  # colours stored per weapon; the rest are fixed in the shader
MATERIAL_DEFAULTS = {
    "brass": {"color": (0.72, 0.56, 0.22, 1.0), "metallic": 1.0, "roughness": 0.3},
    "shell": {"color": (0.55, 0.05, 0.04, 1.0), "metallic": 0.0, "roughness": 0.45},
    "copper": {"color": (0.62, 0.31, 0.17, 1.0), "metallic": 1.0, "roughness": 0.35},
    "metal": {"color": (0.42, 0.43, 0.45, 1.0), "metallic": 0.9, "roughness": 0.35},
    "body": {"color": (0.10, 0.10, 0.11, 1.0), "metallic": 0.0, "roughness": 0.65},
    "accent": {"color": (0.78, 0.36, 0.12, 1.0), "metallic": 0.2, "roughness": 0.5},
    "dark": {"color": (0.02, 0.02, 0.022, 1.0), "metallic": 0.3, "roughness": 0.9},
    "glass": {"color": (0.05, 0.10, 0.16, 1.0), "metallic": 0.9, "roughness": 0.05},
}


def hull2d(pts):
    """Convex hull (Andrew monotone chain), counter-clockwise."""
    pts = sorted(set((round(float(a), 7), round(float(b), 7)) for a, b in pts))
    if len(pts) <= 2:
        return pts

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower = []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    upper = []
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return lower[:-1] + upper[:-1]


def _unit(x, y):
    ln = math.hypot(x, y) or 1.0
    return x / ln, y / ln


def _outward(h):
    """Outward normal of every edge of a convex counter-clockwise outline."""
    out = []
    for i in range(len(h)):
        a, b = h[i], h[(i + 1) % len(h)]
        out.append(_unit(b[1] - a[1], a[0] - b[0]))
    return out


def _min_width(h):
    nrm = _outward(h)
    best = 1e9
    for i, n in enumerate(nrm):
        c = n[0] * h[i][0] + n[1] * h[i][1]
        best = min(best, max(c - (n[0] * p[0] + n[1] * p[1]) for p in h))
    return best


def round_corners(h, cut, keep):
    """Turns the sharp corners of a convex outline into short arcs."""
    n = len(h)
    pts = []
    for i in range(n):
        p, a, b = h[i], h[i - 1], h[(i + 1) % n]
        din, dout = _unit(p[0] - a[0], p[1] - a[1]), _unit(b[0] - p[0], b[1] - p[1])
        turn = math.acos(max(-1.0, min(1.0, din[0] * dout[0] + din[1] * dout[1])))
        d = min(cut, 0.36 * math.hypot(p[0] - a[0], p[1] - a[1]), 0.36 * math.hypot(b[0] - p[0], b[1] - p[1]))
        if turn > math.radians(30) and d > keep:
            s = (p[0] - din[0] * d, p[1] - din[1] * d)
            e = (p[0] + dout[0] * d, p[1] + dout[1] * d)
            pts.append(s)
            pts.append((0.25 * s[0] + 0.5 * p[0] + 0.25 * e[0], 0.25 * s[1] + 0.5 * p[1] + 0.25 * e[1]))
            pts.append(e)
        else:
            pts.append(p)
    return pts


def inset(h, d):
    """Every edge of a convex outline moved inwards by d."""
    nrm = _outward(h)
    out = []
    for i, p in enumerate(h):
        n1, n2 = nrm[i - 1], nrm[i]
        c1 = n1[0] * h[i - 1][0] + n1[1] * h[i - 1][1] - d
        c2 = n2[0] * p[0] + n2[1] * p[1] - d
        det = n1[0] * n2[1] - n1[1] * n2[0]
        if abs(det) < 1e-4:
            out.append((p[0] - n2[0] * d, p[1] - n2[1] * d))
        else:
            out.append(((c1 * n2[1] - n1[1] * c2) / det, (n1[0] * c2 - c1 * n2[0]) / det))
    return out


class Builder:
    """Collects triangles per material. Points in 2D profiles are (z, y)."""

    default_hi = True

    def __init__(self, name, body_color=None, hi=None):
        self.name = name
        self.hi = Builder.default_hi if hi is None else hi
        self.d = {m: {"p": [], "n": [], "i": [], "t": []} for m in MAT_ORDER}
        self.part = 0  # moving part being built: 0 frame, 1 magazine, 2 slide / bolt, 3 pump
        self.edge = False  # bevels: the shader rubs them bright
        self.sockets = {}
        self.materials = {m: dict(v) for m, v in MATERIAL_DEFAULTS.items()}
        if body_color is not None:
            self.materials["body"]["color"] = tuple(body_color) + (1.0,)

    # ------------------------------------------------------------ low level
    def _add(self, mat, pos, nrm, tris):
        d = self.d[mat]
        base = len(d["p"])
        pos = np.asarray(pos, float)
        nrm = np.asarray(nrm, float)
        d["p"].extend(pos.tolist())
        d["t"].extend([self.part + (4 if self.edge else 0)] * len(pos))
        d["n"].extend(nrm.tolist())
        for a, b, c in tris:
            g = np.cross(pos[b] - pos[a], pos[c] - pos[a])
            if np.dot(g, g) < 1e-16:
                continue  # degenerate
            if np.dot(g, nrm[a] + nrm[b] + nrm[c]) < 0:
                b, c = c, b  # make the winding counter-clockwise around the normal
            d["i"].append((base + a, base + b, base + c))

    # ------------------------------------------------------------ primitives
    def prism(self, mat, pts_zy, x0, x1):
        """Convex (z, y) outline extruded along X from x0 to x1."""
        h = hull2d(pts_zy)
        n = len(h)
        if n < 3:
            return
        small = min(x1 - x0, _min_width(h))
        if self.hi and small >= 0.0032:
            self._rounded(mat, h, x0, x1, small)
            return
        cz = sum(p[0] for p in h) / n
        cy = sum(p[1] for p in h) / n
        for x, nx in ((x1, 1.0), (x0, -1.0)):
            self._add(mat, [(x, y, z) for z, y in h], [(nx, 0, 0)] * n, [(0, i, i + 1) for i in range(1, n - 1)])
        for i in range(n):
            za, ya = h[i]
            zb, yb = h[(i + 1) % n]
            dz, dy = zb - za, yb - ya
            length = math.hypot(dz, dy)
            if length < 1e-9:
                continue
            nz, ny = dy / length, -dz / length
            if nz * ((za + zb) / 2 - cz) + ny * ((ya + yb) / 2 - cy) < 0:
                nz, ny = -nz, -ny
            self._add(
                mat,
                [(x0, ya, za), (x1, ya, za), (x1, yb, zb), (x0, yb, zb)],
                [(0, ny, nz)] * 4,
                [(0, 1, 2), (0, 2, 3)],
            )

    def prism_z(self, mat, pts_xy, z0, z1):
        """Convex (x, y) cross section extruded along the barrel (handguards, dust covers)."""
        h = hull2d(pts_xy)
        if len(h) < 3:
            return
        self._rounded(mat, h, z0, z1, min(z1 - z0, _min_width(h)), lambda e, a, b: (a, b, e), self.hi)

    def octagon(self, mat, z0, z1, y, rx, ry, xc=0.0, k=0.55):
        if not self.hi:
            pts = [(xc + sx * a, y + sy * c) for sx in (-1, 1) for sy in (-1, 1) for a, c in ((rx, ry * k), (rx * k, ry))]
            self.prism_z(mat, pts, z0, z1)
            return
        p = 2.0 + 1.6 * k  # superellipse: between a circle and the old octagon
        pts = []
        for i in range(20):
            a = 2.0 * math.pi * (i + 0.5) / 20
            ca, sa = math.cos(a), math.sin(a)
            pts.append((xc + math.copysign(abs(ca) ** (2 / p), ca) * rx, y + math.copysign(abs(sa) ** (2 / p), sa) * ry))
        self.prism_z(mat, pts, z0, z1)

    def _rounded(self, mat, h, x0, x1, small, tr=None, bevel=True):
        """h = convex outline, extruded along a third axis from x0 to x1; tr maps (along, a, b) to model space.
        Corners of the outline become arcs, the rims at both ends are rounded over."""
        tr = tr or (lambda e, a, b: (e, b, a))
        b = min(0.0052, 0.28 * small, 0.3 * (x1 - x0)) if bevel else 0.0
        if bevel and small > 0.009:
            h = round_corners(h, min(0.013, 0.38 * small), 0.0012)
        n = len(h)
        nrm = _outward(h)
        # normals at the corners of the outline: averaged where it curves, split where it really turns
        smooth = [nrm[i - 1][0] * nrm[i][0] + nrm[i - 1][1] * nrm[i][1] > 0.72 for i in range(n)]
        avg = [_unit(nrm[i - 1][0] + nrm[i][0], nrm[i - 1][1] + nrm[i][1]) for i in range(n)]
        # rings from the flank to the end face: (inset of the outline, distance from the end, share of side normal)
        rings = [(0.0, b, 1.0, 0.0)]
        if b > 0.0022:
            rings.append((0.29 * b, 0.29 * b, 0.707, 0.707))
        if b > 0:
            rings.append((b, 0.0, 0.0, 1.0))
        outlines = [h if r[0] == 0 else inset(h, r[0]) for r in rings]
        cap = outlines[-1]
        for x, s in ((x1, 1.0), (x0, -1.0)):
            self._add(mat, [tr(x, z, y) for z, y in cap], [tr(s, 0.0, 0.0)] * n, [(0, i, i + 1) for i in range(1, n - 1)])
        quad = [(0, 1, 2), (0, 2, 3)]
        for i in range(n):
            j = (i + 1) % n
            na = avg[i] if smooth[i] else nrm[i]
            nb = avg[j] if smooth[j] else nrm[i]
            (za, ya), (zb, yb) = h[i], h[j]
            va, vb = tr(0.0, na[0], na[1]), tr(0.0, nb[0], nb[1])
            self._add(mat, [tr(x0 + b, za, ya), tr(x1 - b, za, ya), tr(x1 - b, zb, yb), tr(x0 + b, zb, yb)], [va, va, vb, vb], quad)
            if b <= 0:
                continue
            for end, side in ((x1, 1.0), (x0, -1.0)):
                for k in range(len(rings) - 1):
                    o0, o1 = outlines[k], outlines[k + 1]
                    xa, xb = end - side * rings[k][1], end - side * rings[k + 1][1]

                    def normal(v, k2):
                        return tr(side * rings[k2][3], v[0] * rings[k2][2], v[1] * rings[k2][2])

                    self.edge = True
                    self._add(mat, [tr(xa, *o0[i]), tr(xb, *o1[i]), tr(xb, *o1[j]), tr(xa, *o0[j])],
                              [normal(na, k), normal(na, k + 1), normal(nb, k + 1), normal(nb, k)], quad)
                    self.edge = False

    def cartridge(self, x, y, z, r=0.0047, length=0.046):
        """A live round lying along the barrel, rim at the back, centred on z."""
        a = z - length / 2
        self.lathe("brass", [(0.0, 0.0), (r, 0.0), (r, 0.0022), (r * 0.82, 0.0028), (r * 0.82, 0.0038), (r * 0.96, 0.0048),
                             (r * 0.94, length * 0.58), (r * 0.72, length * 0.66), (r * 0.72, length * 0.70)],
                   (x, y, a), "z", segs=10)
        self.lathe("copper", [(r * 0.68, length * 0.70), (r * 0.62, length * 0.84), (r * 0.38, length * 0.95), (0.0, length)],
                   (x, y, a), "z", segs=10, smooth=True)

    def box(self, mat, z0, z1, y0, y1, xh, xc=0.0):
        self.prism(mat, [(z0, y0), (z1, y0), (z1, y1), (z0, y1)], xc - xh, xc + xh)

    def strip(self, mat, pts, thick, xh, xc=0.0):
        """Thick polyline in the (z, y) plane (curved magazines, stocks) with mitred joints."""
        pts = [np.array(p, float) for p in pts]
        if isinstance(thick, (int, float)):
            thick = [thick] * len(pts)
        normals = []
        for i, p in enumerate(pts):
            dirs = []
            if i > 0:
                dirs.append(p - pts[i - 1])
            if i < len(pts) - 1:
                dirs.append(pts[i + 1] - p)
            d = sum(v / np.linalg.norm(v) for v in dirs)
            d = d / np.linalg.norm(d)
            normals.append(np.array([-d[1], d[0]]))
        small = min(2 * xh, min(thick))
        if self.hi and small >= 0.0032:
            self._ribbon(mat, pts, thick, normals, xc - xh, xc + xh, min(0.0048, 0.27 * small))
            return
        for i in range(len(pts) - 1):
            quad = [
                pts[i] + normals[i] * thick[i] / 2,
                pts[i] - normals[i] * thick[i] / 2,
                pts[i + 1] + normals[i + 1] * thick[i + 1] / 2,
                pts[i + 1] - normals[i + 1] * thick[i + 1] / 2,
            ]
            self.prism(mat, [(q[0], q[1]) for q in quad], xc - xh, xc + xh)

    def _ribbon(self, mat, pts, thick, normals, x0, x1, b):
        """A strip as one solid: no seams between segments, bevelled along both flanks."""
        n = len(pts)

        def rails(shrink, pull):
            left = [pts[i] + normals[i] * (thick[i] / 2 - shrink) for i in range(n)]
            right = [pts[i] - normals[i] * (thick[i] / 2 - shrink) for i in range(n)]
            for side in (left, right):
                for end, nxt in ((0, 1), (n - 1, n - 2)):
                    d = side[nxt] - side[end]
                    side[end] = side[end] + d / np.linalg.norm(d) * min(pull, 0.4 * np.linalg.norm(d))
            return left, right

        quad = [(0, 1, 2), (0, 2, 3)]
        ol, orr = rails(0.0, 0.0)
        il, ir = rails(b, b)
        for x, s in ((x1, 1.0), (x0, -1.0)):
            for i in range(n - 1):
                self._add(mat, [(x, q[1], q[0]) for q in (il[i], il[i + 1], ir[i + 1], ir[i])], [(s, 0, 0)] * 4, quad)
        # outline: out along the left rail, back along the right one
        outer = ol + orr[::-1]
        inner = il + ir[::-1]
        m = len(outer)
        centre = []  # outward normal of each outline edge
        for i in range(m):
            a, c = outer[i], outer[(i + 1) % m]
            nz, ny = _unit(c[1] - a[1], a[0] - c[0])
            if i < n - 1:
                ref = normals[i] + normals[i + 1]
            elif i == n - 1:
                ref = pts[-1] - pts[-2]
            elif i < m - 1:
                k = m - 2 - i
                ref = -(normals[k] + normals[k + 1])
            else:
                ref = pts[0] - pts[1]
            if nz * ref[0] + ny * ref[1] < 0:
                nz, ny = -nz, -ny
            centre.append(np.array([nz, ny]))
        ends = {n - 1, m - 1}
        for i in range(m):
            j = (i + 1) % m
            a, c = outer[i], outer[j]

            def vertex_normal(edge, other):
                if edge in ends or other in ends:
                    return centre[edge]
                v = centre[edge] + centre[other]
                return v / (np.linalg.norm(v) or 1.0)

            na, nb = vertex_normal(i, (i - 1) % m), vertex_normal(i, j)
            va, vb = (0.0, na[1], na[0]), (0.0, nb[1], nb[0])
            self._add(mat, [(x0 + b, a[1], a[0]), (x1 - b, a[1], a[0]), (x1 - b, c[1], c[0]), (x0 + b, c[1], c[0])], [va, va, vb, vb], quad)
            for x, xs, s in ((x1, x1 - b, 1.0), (x0, x0 + b, -1.0)):
                ia, ic = inner[i], inner[j]
                e = (s, 0, 0)
                self.edge = True
                self._add(mat, [(xs, a[1], a[0]), (x, ia[1], ia[0]), (x, ic[1], ic[0]), (xs, c[1], c[0])], [va, e, e, vb], quad)
                self.edge = False

    def lathe(self, mat, profile, center=(0.0, 0.0, 0.0), axis="z", segs=14, smooth=False):
        """Surface of revolution. profile = [(radius, height), ...] from one end cap to the other,
        height along `axis`. Normals are smooth around the ring; along the profile they are
        per-segment (hard edges) unless smooth=True."""
        cx, cy, cz = center
        pr = [(float(r), float(h)) for r, h in profile]
        rmax = max(r for r, _ in pr)
        if self.hi and rmax > 0.004:
            segs = max(segs, min(30, int(round(segs * (1.6 if rmax < 0.008 else 2.1)))))
        seg_n = []
        for (r0, h0), (r1, h1) in zip(pr[:-1], pr[1:]):
            dr, dh = r1 - r0, h1 - h0
            ln = math.hypot(dr, dh) or 1.0
            seg_n.append((dh / ln, -dr / ln))  # outward normal in the (radius, height) plane

        def to_world(u, v, h):
            if axis == "z":
                return (cx + u, cy + v, cz + h)
            if axis == "y":
                return (cx + u, cy + h, cz + v)
            return (cx + h, cy + u, cz + v)  # axis x

        for k in range(len(pr) - 1):
            ends = []
            for end in (0, 1):
                idx = k + end
                if smooth:
                    nbrs = [seg_n[j] for j in (idx - 1, idx) if 0 <= j < len(seg_n)]
                    nr = sum(n[0] for n in nbrs) / len(nbrs)
                    nh = sum(n[1] for n in nbrs) / len(nbrs)
                    ln = math.hypot(nr, nh) or 1.0
                    nr, nh = nr / ln, nh / ln
                else:
                    nr, nh = seg_n[k]
                ends.append((pr[idx], (nr, nh)))
            pos, nrm = [], []
            for (r, h), (nr, nh) in ends:
                for j in range(segs):
                    a = 2 * math.pi * j / segs
                    ca, sa = math.cos(a), math.sin(a)
                    pos.append(to_world(r * ca, r * sa, h))
                    nrm.append(self._nrm(axis, nr * ca, nr * sa, nh))
            tris = []
            for j in range(segs):
                j2 = (j + 1) % segs
                tris.append((j, j2, segs + j2))
                tris.append((j, segs + j2, segs + j))
            self._add(mat, pos, nrm, tris)

    @staticmethod
    def _nrm(axis, u, v, h):
        if axis == "z":
            return (u, v, h)
        if axis == "y":
            return (u, h, v)
        return (h, u, v)

    def cyl(self, mat, axis, center, length, r0, r1=None, segs=12, caps=True):
        r1 = r0 if r1 is None else r1
        hl = length / 2
        prof = [(0, -hl), (r0, -hl), (r1, hl), (0, hl)] if caps else [(r0, -hl), (r1, hl)]
        c = min(0.0018, 0.16 * min(r0, r1), 0.3 * length)
        if caps and self.hi and c > 0.0005:  # chamfered ends
            prof = [(0, -hl), (r0 - c, -hl), (r0, -hl + c), (r1, hl - c), (r1 - c, hl), (0, hl)]
        self.lathe(mat, prof, center, axis, segs)

    def tube(self, mat, z, y, r_out, r_in, length, x=0.0, segs=16):
        """Open muzzle end at z: a ring face with a dark bore going back into it."""
        c = min(0.0014, (r_out - r_in) * 0.3)
        self.lathe(mat, [(r_out, -length), (r_out, -c), (r_out - c, 0.0), (r_in, 0.0)], (x, y, z), "z", segs)
        self.lathe("dark", [(r_in, 0.0), (r_in * 0.85, -0.001), (0.0, -0.0012)], (x, y, z), "z", segs)

    def ball(self, mat, center, r, segs=12):
        prof = [(r * math.sin(math.pi * k / 7), -r * math.cos(math.pi * k / 7)) for k in range(8)]
        self.lathe(mat, prof, center, "x", segs, smooth=True)

    def socket(self, name, pos):
        self.sockets[name] = tuple(float(v) for v in pos)

    # --------------------------------------------------------------- export
    def arrays(self):
        out = {}
        for m in MAT_ORDER:
            d = self.d[m]
            if not d["i"]:
                continue
            p = np.asarray(d["p"], np.float32)
            n = np.asarray(d["n"], np.float32)
            n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
            # planar UVs from the dominant normal axis, 1 uv unit = 40 cm
            ax = np.argmax(np.abs(n), axis=1)
            uv = np.zeros((len(p), 2), np.float32)
            for k, (a, b) in enumerate(((2, 1), (0, 2), (0, 1))):  # x-normal: (z,y), y-normal: (x,z), z-normal: (x,y)
                mask = ax == k
                uv[mask, 0] = p[mask, a] * 2.5
                uv[mask, 1] = p[mask, b] * 2.5
            out[m] = (p, n, uv, np.asarray(d["i"], np.uint32))
        return out

    def triangle_count(self):
        return sum(len(self.d[m]["i"]) for m in MAT_ORDER)

    def bounds(self):
        pts = np.concatenate([np.asarray(self.d[m]["p"], float) for m in MAT_ORDER if self.d[m]["p"]])
        return pts.min(axis=0), pts.max(axis=0)


def export_glb(path, b, extras=None):
    arrays = b.arrays()
    binbuf = bytearray()
    views, accessors, prims, mats = [], [], [], []

    def add_view(data, target):
        while len(binbuf) % 4:
            binbuf.append(0)
        views.append({"buffer": 0, "byteOffset": len(binbuf), "byteLength": len(data), "target": target})
        binbuf.extend(data)
        return len(views) - 1

    for m in MAT_ORDER:
        if m not in arrays:
            continue
        p, n, uv, idx = arrays[m]
        mat = b.materials[m]
        mats.append(
            {
                "name": m,
                "pbrMetallicRoughness": {
                    "baseColorFactor": list(mat["color"]),
                    "metallicFactor": mat["metallic"],
                    "roughnessFactor": mat["roughness"],
                },
            }
        )
        base = len(accessors)
        accessors.append(
            {"bufferView": add_view(p.tobytes(), 34962), "componentType": 5126, "count": len(p), "type": "VEC3",
             "min": p.min(axis=0).tolist(), "max": p.max(axis=0).tolist()}
        )
        accessors.append({"bufferView": add_view(n.tobytes(), 34962), "componentType": 5126, "count": len(n), "type": "VEC3"})
        accessors.append({"bufferView": add_view(uv.tobytes(), 34962), "componentType": 5126, "count": len(uv), "type": "VEC2"})
        if len(p) < 65536:
            ib, ctype = idx.astype(np.uint16).tobytes(), 5123
        else:
            ib, ctype = idx.tobytes(), 5125
        accessors.append(
            {"bufferView": add_view(ib, 34963), "componentType": ctype, "count": int(idx.size), "type": "SCALAR"}
        )
        prims.append(
            {"attributes": {"POSITION": base, "NORMAL": base + 1, "TEXCOORD_0": base + 2}, "indices": base + 3,
             "material": len(mats) - 1, "mode": 4}
        )

    nodes = [{"name": b.name, "mesh": 0, "children": list(range(1, 1 + len(b.sockets)))}]
    for sname, pos in b.sockets.items():
        nodes.append({"name": sname, "translation": list(pos)})
    gltf = {
        "asset": {"version": "2.0", "generator": "TacticalFPS gen_weapons.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": nodes,
        "meshes": [{"name": b.name, "primitives": prims}],
        "materials": mats,
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(binbuf)}],
    }
    if extras:
        gltf["nodes"][0]["extras"] = extras

    js = json.dumps(gltf, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    binbuf.extend(b"\0" * (-len(binbuf) % 4))
    total = 12 + 8 + len(js) + 8 + len(binbuf)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<I4s", len(js), b"JSON"))
        f.write(js)
        f.write(struct.pack("<I4s", len(binbuf), b"BIN\0"))
        f.write(binbuf)
    return total


def load_glb(path):
    """Minimal reader used for validation and previews. Returns (gltf_json, {material: (P, N, UV, I)})."""
    data = open(path, "rb").read()
    magic, version, length = struct.unpack_from("<4sII", data, 0)
    assert magic == b"glTF" and version == 2 and length == len(data), "bad GLB header"
    jlen, jtype = struct.unpack_from("<I4s", data, 12)
    assert jtype == b"JSON"
    gltf = json.loads(data[20:20 + jlen])
    boff = 20 + jlen
    blen, btype = struct.unpack_from("<I4s", data, boff)
    assert btype == b"BIN\0"
    blob = data[boff + 8:boff + 8 + blen]

    def read(acc_i):
        acc = gltf["accessors"][acc_i]
        view = gltf["bufferViews"][acc["bufferView"]]
        comps = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[acc["type"]]
        dtype = {5126: np.float32, 5123: np.uint16, 5125: np.uint32}[acc["componentType"]]
        arr = np.frombuffer(blob, dtype=dtype, count=acc["count"] * comps, offset=view["byteOffset"])
        return arr.reshape(-1, comps) if comps > 1 else arr

    out = {}
    for prim in gltf["meshes"][0]["primitives"]:
        a = prim["attributes"]
        name = gltf["materials"][prim["material"]]["name"]
        out[name] = (read(a["POSITION"]), read(a["NORMAL"]), read(a["TEXCOORD_0"]), read(prim["indices"]).reshape(-1, 3))
    return gltf, out


def validate_glb(path):
    """Structural and geometric checks. Raises AssertionError on the first problem; returns stats."""
    gltf, mats = load_glb(path)
    tris = 0
    bad_winding = 0
    for name, (p, n, uv, idx) in mats.items():
        assert np.isfinite(p).all() and np.isfinite(n).all() and np.isfinite(uv).all(), f"{name}: NaN/inf"
        assert idx.max() < len(p), f"{name}: index out of range"
        assert np.allclose(np.linalg.norm(n, axis=1), 1.0, atol=1e-3), f"{name}: normals not unit length"
        a, bb, c = p[idx[:, 0]], p[idx[:, 1]], p[idx[:, 2]]
        g = np.cross(bb - a, c - a)
        assert (np.einsum("ij,ij->i", g, g) > 1e-18).all(), f"{name}: degenerate triangle"
        avg_n = n[idx[:, 0]] + n[idx[:, 1]] + n[idx[:, 2]]
        bad_winding += int((np.einsum("ij,ij->i", g, avg_n) < 0).sum())
        tris += len(idx)
    assert bad_winding == 0, f"{bad_winding} triangles wound against their normals"
    names = [m["name"] for m in gltf["materials"]]
    assert set(names) <= set(MAT_ORDER), f"unexpected materials {names}"
    sockets = {nd["name"] for nd in gltf["nodes"][1:]}
    assert "muzzle" in sockets or gltf["nodes"][0].get("extras", {}).get("class") in ("knife", "grenade"), "missing muzzle socket"
    allp = np.concatenate([m[0] for m in mats.values()])
    return {"triangles": tris, "vertices": int(sum(len(m[0]) for m in mats.values())),
            "min": allp.min(axis=0), "max": allp.max(axis=0), "materials": names, "sockets": sorted(sockets)}


def export_wmesh(path, b):
    """Compact runtime format read by src/game/WeaponMesh.h (little endian):
    'WMS2', u32 nverts, u32 nidx, u32 nsock, float colors[3][3] (sRGB metal, body, accent),
    nverts * {float pos[3], float nrm[3], float mat = material + 8 * part + 32 * bevel}, nidx * u32,
    nsock * {char name[8], float pos[3]}."""
    import struct
    verts, idx = [], []
    arrs = b.arrays()
    arrs_part = {m: b.d[m]["t"] for m in MAT_ORDER}
    for mi, m in enumerate(MAT_ORDER):
        d = arrs.get(m)
        if d is None:
            continue
        p, n, uv, i = d
        base = len(verts)
        for k in range(len(p)):
            verts.append((p[k][0], p[k][1], p[k][2], n[k][0], n[k][1], n[k][2], float(mi + 8 * arrs_part[m][k])))
        idx.extend(int(x) + base for x in i.reshape(-1))
    assert len(verts) < 65536
    out = bytearray(b"WMS2")
    out += struct.pack("<III", len(verts), len(idx), len(b.sockets))
    for m in MAT_ORDER[:SKIN_MATS]:
        out += struct.pack("<3f", *b.materials[m]["color"][:3])
    for v in verts:
        out += struct.pack("<7f", *v)
    out += struct.pack("<%dI" % len(idx), *idx)
    for name, pos in b.sockets.items():
        out += struct.pack("<8s3f", name.encode(), *pos)
    with open(path, "wb") as f:
        f.write(out)
    return len(out)
