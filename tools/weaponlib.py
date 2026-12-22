"""Tiny procedural mesh toolkit and glTF 2.0 (.glb) exporter. Pure Python + numpy.

Model space (glTF convention): +Y up, +Z is the direction the weapon points,
+X is the weapon's LEFT side (so the ejection port sits at -X). Units are metres.
The origin is the hand position on the pistol grip.

Every model has up to three materials, named so the skin system can target them:
  metal   - steel parts (barrel, receiver, slide)
  body    - stock, grip, handguard (polymer or wood)
  accent  - sights, muzzle devices, magazine plates (gets the skin's accent colour)
Empty child nodes are exported as sockets: "muzzle" and "ejector".
"""
import json
import math
import struct

import numpy as np

MAT_ORDER = ["metal", "body", "accent"]
MATERIAL_DEFAULTS = {
    "metal": {"color": (0.42, 0.43, 0.45, 1.0), "metallic": 0.9, "roughness": 0.35},
    "body": {"color": (0.10, 0.10, 0.11, 1.0), "metallic": 0.0, "roughness": 0.65},
    "accent": {"color": (0.78, 0.36, 0.12, 1.0), "metallic": 0.2, "roughness": 0.5},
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


class Builder:
    """Collects triangles per material. Points in 2D profiles are (z, y)."""

    def __init__(self, name, body_color=None):
        self.name = name
        self.d = {m: {"p": [], "n": [], "i": [], "t": []} for m in MAT_ORDER}
        self.part = 0  # moving part being built: 0 frame, 1 magazine, 2 slide / bolt, 3 pump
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
        d["t"].extend([self.part] * len(pos))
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
        for i in range(len(pts) - 1):
            quad = [
                pts[i] + normals[i] * thick[i] / 2,
                pts[i] - normals[i] * thick[i] / 2,
                pts[i + 1] + normals[i + 1] * thick[i + 1] / 2,
                pts[i + 1] - normals[i + 1] * thick[i + 1] / 2,
            ]
            self.prism(mat, [(q[0], q[1]) for q in quad], xc - xh, xc + xh)

    def lathe(self, mat, profile, center=(0.0, 0.0, 0.0), axis="z", segs=14, smooth=False):
        """Surface of revolution. profile = [(radius, height), ...] from one end cap to the other,
        height along `axis`. Normals are smooth around the ring; along the profile they are
        per-segment (hard edges) unless smooth=True."""
        cx, cy, cz = center
        pr = [(float(r), float(h)) for r, h in profile]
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
        self.lathe(mat, prof, center, axis, segs)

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
    'WMS1', u32 nverts, u32 nidx, u32 nsock, float colors[3][3] (sRGB metal, body, accent),
    nverts * {float pos[3], float nrm[3], float mat}, nidx * u32, nsock * {char name[8], float pos[3]}."""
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
            verts.append((p[k][0], p[k][1], p[k][2], n[k][0], n[k][1], n[k][2], float(mi + 3 * arrs_part[m][k])))
        idx.extend(int(x) + base for x in i.reshape(-1))
    assert len(verts) < 65536
    out = bytearray(b"WMS1")
    out += struct.pack("<III", len(verts), len(idx), len(b.sockets))
    for m in MAT_ORDER:
        out += struct.pack("<3f", *b.materials[m]["color"][:3])
    for v in verts:
        out += struct.pack("<7f", *v)
    out += struct.pack("<%dI" % len(idx), *idx)
    for name, pos in b.sockets.items():
        out += struct.pack("<8s3f", name.encode(), *pos)
    with open(path, "wb") as f:
        f.write(out)
    return len(out)
