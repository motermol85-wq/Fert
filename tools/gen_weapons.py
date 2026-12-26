#!/usr/bin/env python3
"""Generates original low-poly weapon models (glTF binary) for every weapon in the catalogue.

    python3 tools/gen_weapons.py [output_dir]      default: assets/models/weapons

The shapes follow real-world firearm archetypes (and nothing from any other game's art).
They are game-ready blockouts: correct proportions in metres, three named material slots
for the skin system, muzzle / ejector sockets. Final hero art can replace the .glb files
one-for-one; the file names are the weapon ids from src/content/Content.cpp.
"""
import os
import re
import sys
from contextlib import contextmanager

from weaponlib import Builder, export_glb, export_wmesh, validate_glb

WOOD = (0.34, 0.20, 0.09)
POLY = (0.07, 0.07, 0.08)
OLIVE = (0.22, 0.26, 0.16)


# ------------------------------------------------------------------ shared parts

MAG, SLIDE, PUMP = 1, 2, 3


@contextmanager
def moving(b, part):
    """Geometry built inside belongs to a part the game animates on its own."""
    old, b.part = b.part, part
    try:
        yield
    finally:
        b.part = old


def is_wood(b):
    c = b.materials["body"]["color"]
    return c[0] > c[1] * 1.4


def grip(b, zt, yt, drop, depth, slant, xh, mat="body"):
    """Pistol grip: top edge at height yt, leaning backwards by `slant`."""
    b.prism(mat, [(zt, yt), (zt - depth, yt), (zt - depth - slant, yt - drop), (zt - slant, yt - drop)], -xh, xh)
    if not b.hi or drop < 0.07:
        return

    def at(t, s):  # t: down the grip 0..1, s: front to back 0..1
        return zt - slant * t - depth * s, yt - drop * t

    panel = "body" if mat != "body" else "dark"
    for sx in (-1, 1):  # side panels with checkering and two screws
        corners = [at(0.16, 0.12), at(0.16, 0.86), at(0.92, 0.86), at(0.92, 0.12)]
        b.prism(panel, corners, sx * (xh + 0.0001) - 0.0009, sx * (xh + 0.0001) + 0.0009)
        for row in range(7):
            for col in range(4):
                z, y = at(0.23 + row * 0.1, 0.23 + col * 0.17 + (0.04 if row % 2 else 0.0))
                b.box(mat if panel == "dark" else "dark", z - 0.0019, z + 0.0019, y - 0.0019, y + 0.0019, 0.0006,
                      xc=sx * (xh + 0.0013))
        for t in (0.2, 0.86):
            z, y = at(t, 0.5)
            b.cyl("metal", "x", (sx * (xh + 0.0012), y, z), 0.002, 0.0034, segs=10)
    z0, y0 = at(1.0, -0.04)
    z1, y1 = at(1.0, 1.06)
    b.prism("dark", [(z0, y0), (z1, y1), (z1, y1 - 0.006), (z0, y0 - 0.006)], -xh - 0.0012, xh + 0.0012)  # butt cap


def trigger_group(b, z, ytop, length=0.05, drop=0.048):
    if not b.hi:
        b.box("metal", z + length - 0.005, z + length, ytop - drop, ytop, 0.0055)
        b.box("metal", z, z + length, ytop - drop, ytop - drop + 0.005, 0.0055)
        b.box("metal", z + 0.012, z + 0.018, ytop - 0.034, ytop, 0.003)
        return
    b.strip("metal", [(z + length - 0.002, ytop), (z + length, ytop - drop * 0.55), (z + length - 0.006, ytop - drop * 0.9),
                      (z + length - 0.017, ytop - drop + 0.002), (z + 0.012, ytop - drop + 0.002), (z - 0.002, ytop - drop + 0.010)],
            0.0046, 0.0056)
    k = min(1.0, drop / 0.046)
    b.strip("metal", [(z + 0.018, ytop + 0.002), (z + 0.0135, ytop - 0.012 * k), (z + 0.013, ytop - 0.023 * k),
                      (z + 0.0165, ytop - 0.031 * k), (z + 0.020, ytop - 0.035 * k)], 0.0052, 0.0028)


def muzzle(b, z, y, r, mat="metal", x=0.0, bore=0.55):
    """Crowned muzzle with a real bore hole, just in front of whatever ends at z."""
    if b.hi:
        b.tube(mat, z + 0.0035, y, r, r * bore, 0.008, x=x)


def pin(b, z, y, xh, r=0.0032):
    """Cross pin showing on both flanks."""
    if b.hi:
        b.cyl("metal", "x", (0, y, z), xh * 2 + 0.0018, r, segs=10)
        b.cyl("dark", "x", (0, y, z), xh * 2 + 0.0026, r * 0.45, segs=8)


def sling_loop(b, z, y, x):
    if b.hi:
        for dz in (-0.009, 0.009):
            b.box("metal", z + dz - 0.0017, z + dz + 0.0017, y - 0.012, y, 0.0017, xc=x)
        b.box("metal", z - 0.0107, z + 0.0107, y - 0.015, y - 0.0115, 0.0017, xc=x)


def slot(b, z0, z1, y0, y1, x, mat="dark"):
    """A recess drawn on a flank whose surface is at x."""
    sign = 1.0 if x > 0 else -1.0
    b.box(mat, z0, z1, y0, y1, 0.0008, xc=x + sign * 0.0003)


def bipod(b, z, y, length=0.17, spread=0.045, lean=0.03):
    """Folded-down legs under the barrel."""
    b.box("metal", z - 0.018, z + 0.018, y - 0.012, y + 0.004, 0.017)
    for sx in (-1, 1):
        b.strip("metal", [(z, y - 0.010), (z + lean, y - length)], 0.009, 0.0042, xc=sx * spread * 0.55)
        b.box("dark", z + lean - 0.014, z + lean + 0.014, y - length - 0.008, y - length + 0.002, 0.0075, xc=sx * spread * 0.55)


def rail(b, z0, z1, y, xh=0.0105):
    b.box("metal", z0, z1, y, y + 0.004, xh)
    z = z0 + 0.004
    while z + 0.007 < z1:
        b.box("metal", z, z + 0.007, y + 0.004, y + 0.0085, xh)
        z += 0.0135


def scope(b, zc, y, length=0.30, r=0.0155, bell=0.0265):
    h = length / 2
    prof = [(0, -h), (0.022, -h), (0.022, -h + 0.04), (r, -h + 0.06), (r, h - 0.07), (bell, h - 0.04), (bell, h), (0, h)]
    b.lathe("body", prof, (0, y, zc), "z", segs=14, smooth=False)
    b.box("accent", zc - 0.012, zc + 0.012, y + r - 0.002, y + r + 0.012, 0.009)          # elevation turret
    b.box("accent", zc - 0.012, zc + 0.012, y - 0.009, y + 0.009, 0.0155 + 0.011)          # windage turret
    for dz in (-0.07, 0.07):
        b.box("metal", zc + dz - 0.012, zc + dz + 0.012, y - 0.032, y - 0.005, 0.0125)     # rings
    if not b.hi:
        return
    b.lathe("body", [(bell, h - 0.004), (bell + 0.002, h), (bell + 0.002, h + 0.012), (bell - 0.003, h + 0.012)], (0, y, zc), "z", segs=16)
    b.lathe("glass", [(bell - 0.003, h + 0.008), (bell * 0.6, h + 0.0105), (0, h + 0.0115)], (0, y, zc), "z", segs=16, smooth=True)
    b.lathe("body", [(0.0235, -h), (0.0235, -h - 0.01), (0.0195, -h - 0.01)], (0, y, zc), "z", segs=16)
    b.lathe("glass", [(0.0195, -h - 0.008), (0.012, -h - 0.0095), (0, -h - 0.010)], (0, y, zc), "z", segs=16, smooth=True)
    for k in range(3):  # knurled zoom ring and turret caps
        b.cyl("dark", "z", (0, y, zc - h + 0.068 + k * 0.007), 0.0035, r + 0.0022, segs=16)
    b.cyl("metal", "y", (0, y + r + 0.0095, zc), 0.005, 0.0095, segs=12)
    b.cyl("metal", "x", (-0.031, y, zc), 0.010, 0.0095, segs=12)
    for dz in (-0.07, 0.07):
        for sx in (-1, 1):
            b.cyl("dark", "x", (sx * 0.0135, y - 0.022, zc + dz), 0.002, 0.0028, segs=8)


def magwell_mag(b, pts, thick, xh, mat="metal"):
    with moving(b, MAG):
        b.strip(mat, pts, thick, xh)
        zb, yb = pts[-1]
        b.box("accent", zb - thick / 2 - 0.004, zb + thick / 2 + 0.004, yb - 0.008, yb, xh + 0.002)
        for k in (-1, 1):  # pressed ribs down the sides
            b.strip("metal", [(z + k * thick * 0.22, y) for z, y in pts], 0.0026, xh + 0.0009)
        if b.hi:
            for z, y in pts[1:-1]:
                b.cyl("dark", "x", (0, y, z), xh * 2 + 0.0012, 0.0019, segs=8)
            zt, yt = pts[0]  # the top rounds, seen when the magazine comes out
            ln = min(0.05, thick * 1.35)
            b.cartridge(-xh * 0.35, yt + 0.0062, zt + 0.001, r=min(0.0052, xh * 0.42), length=ln)
            b.cartridge(xh * 0.35, yt + 0.0030, zt - 0.001, r=min(0.0052, xh * 0.42), length=ln)


def suppressor(b, z0, y, length=0.20, r=0.022):
    b.cyl("body", "z", (0, y, z0 + length / 2), length, r, segs=14)
    muzzle(b, z0 + length, y, r * 0.92, "body", bore=0.38)
    for k in range(3):
        b.cyl("accent", "z", (0, y, z0 + 0.03 + k * 0.07), 0.008, r + 0.002, segs=14)


def finish(b, muzzle_z, muzzle_y, eject=None):
    b.socket("muzzle", (0, muzzle_y, muzzle_z))
    b.socket("ejector", eject if eject else (-0.018, muzzle_y + 0.02, 0.02))
    return b


def serrations(b, z0, z1, y0, y1, xh, n=7, mat="dark"):
    """Grip grooves cut into both sides of a slide or handguard (thin raised ribs read as grooves)."""
    step = (z1 - z0) / n
    for k in range(n):
        z = z0 + k * step + step * 0.25
        b.box(mat, z, z + step * 0.45, y0, y1, xh + 0.0012)


def vents(b, z0, z1, y0, y1, xh, n=6):
    """Cooling slots along a handguard: dark inserts sitting slightly proud of the surface."""
    step = (z1 - z0) / n
    for k in range(n):
        z = z0 + k * step + step * 0.2
        b.box("dark", z, z + step * 0.55, y0, y1, xh + 0.0008)


def ejection_port(b, z0, z1, y0, y1, xh):
    """Ejection port on the left side (-X) with a dust cover edge."""
    b.box("accent", z0, z1, y0, y1, 0.0012, xc=-xh - 0.0010)
    if b.hi:  # the round waiting in the chamber window
        r = min(0.0052, (y1 - y0) * 0.30)
        b.cartridge(-xh - 0.0016, (y0 + y1) / 2 - 0.001, (z0 + z1) / 2, r=r, length=(z1 - z0) * 0.82)
    b.box("metal", z0 - 0.004, z0, y0 - 0.002, y1 + 0.002, 0.0016, xc=-xh - 0.0014)
    b.box("metal", z1, z1 + 0.004, y0 - 0.002, y1 + 0.002, 0.0016, xc=-xh - 0.0014)


def front_sight(b, z, ybase, h=0.034, xh=0.011, wing=0.0025):
    """Sight tower with protective ears and a post."""
    b.box("metal", z - 0.008, z + 0.008, ybase, ybase + h, xh)
    for sx in (-1, 1):
        b.box("metal", z - 0.004, z + 0.004, ybase + h, ybase + h + 0.012, wing, xc=sx * (xh - wing))
    b.box("accent", z - 0.0012, z + 0.0012, ybase + h, ybase + h + 0.010, 0.0012)


def rear_sight(b, z, ybase, xh=0.012, h=0.018):
    """Aperture/notch rear sight: two wings and a base."""
    b.box("metal", z - 0.007, z + 0.007, ybase, ybase + 0.006, xh)
    for sx in (-1, 1):
        b.box("metal", z - 0.007, z + 0.007, ybase + 0.006, ybase + h, 0.0022, xc=sx * (xh - 0.0022))
    b.box("accent", z - 0.002, z + 0.002, ybase + 0.006, ybase + 0.011, 0.0012)


def screws(b, pts, mat="accent"):
    for z, y, x in pts:
        b.box(mat, z - 0.0016, z + 0.0016, y - 0.0016, y + 0.0016, 0.0009, xc=x)


def stamp(b, z, y, x, n=8, h=0.0023, mat="dark"):
    """A line of stamped lettering on a flank at x: short marks of uneven width."""
    if not b.hi:
        return
    sign = 1.0 if x > 0 else -1.0
    for k in range(n):
        w = 0.0012 + 0.0004 * ((k * 7 + 3) % 4)
        b.box(mat, z, z + w, y, y + (h if k % 5 != 3 else h * 0.55), 0.00035, xc=x + sign * 0.0002)
        z += w + 0.0012


def screw_head(b, z, y, x, r=0.0031):
    """Slotted screw sunk into a flank at x."""
    if not b.hi:
        return
    sign = 1.0 if x > 0 else -1.0
    b.cyl("metal", "x", (x, y, z), 0.0018, r, segs=10)
    b.box("dark", z - r * 0.8, z + r * 0.8, y - r * 0.18, y + r * 0.18, 0.0002, xc=x + sign * 0.001)


def sling_socket(b, z, y, x):
    """Push button sling socket: a steel ring with a hole in it, sunk into a flank at x."""
    if not b.hi:
        return
    sign = 1.0 if x > 0 else -1.0
    b.cyl("metal", "x", (x, y, z), 0.0030, 0.0084, segs=14)
    b.cyl("dark", "x", (x + sign * 0.0006, y, z), 0.0028, 0.0052, segs=12)


def butt_ridges(b, z, y0, y1, xh):
    """Grooved rubber face behind a stock that ends at z."""
    if not b.hi:
        return
    y = y0 + 0.004
    while y + 0.007 < y1:
        b.box("dark", z - 0.0036, z, y, y + 0.0072, xh)
        y += 0.0128


def standing_round(b, x, y, z, r=0.0062, length=0.080):
    """A spare cartridge held upright, bullet up, base at height y."""
    b.lathe("brass", [(0.0, 0.0), (r, 0.0), (r, 0.0028), (r * 0.82, 0.0036), (r * 0.82, 0.005), (r * 0.97, 0.0064),
                      (r * 0.94, length * 0.60), (r * 0.70, length * 0.68), (r * 0.70, length * 0.73)], (x, y, z), "y", segs=10)
    b.lathe("copper", [(r * 0.66, length * 0.73), (r * 0.60, length * 0.85), (r * 0.36, length * 0.95), (0.0, length)],
            (x, y, z), "y", segs=10, smooth=True)


# ------------------------------------------------------------------- pistols

def pistol(name, slide_len, slide_h, slide_w, barrel_out=0.004, mag_ext=0.0, hammer=False, comp=False,
           heavy=False, grip_w=0.034):
    b = Builder(name, POLY)
    top = 0.048
    zr, zf = -0.062, -0.062 + slide_len
    bottom = top - slide_h
    xh = slide_w / 2
    with moving(b, SLIDE):
        b.prism("metal", [(zr, bottom + 0.004), (zr + 0.004, bottom), (zf - 0.004, bottom), (zf, bottom + 0.007), (zf, top - 0.009),
                          (zf - 0.015, top), (zr + 0.003, top), (zr, top - 0.004)], -xh, xh)
    fe = zf - 0.015 - (0.02 if heavy else 0.0)
    b.prism("body", [(zr + 0.004, bottom + 0.003), (fe + 0.008, bottom + 0.003), (fe + 0.008, bottom - 0.010), (fe - 0.006, bottom - 0.021),
                     (0.02, bottom - 0.026), (zr + 0.004, bottom - 0.020)], -xh + 0.002, xh - 0.002)  # frame
    if b.hi:
        for k in range(3):  # accessory rail
            z = fe - 0.036 + k * 0.011
            if z > 0.045:
                b.box("body", z, z + 0.006, bottom - 0.027, bottom - 0.019, xh - 0.004)
        b.prism("body", [(zr - 0.012, bottom + 0.004), (zr + 0.012, bottom + 0.003), (zr + 0.012, bottom - 0.018), (zr + 0.002, bottom - 0.012)],
                -xh + 0.004, xh - 0.004)  # beavertail
    if heavy:
        b.box("metal", zf - 0.04, zf - 0.005, bottom - 0.02, bottom, xh - 0.004)                                    # barrel lug
    grip(b, 0.004, bottom + 0.003, 0.112 - (bottom - 0.014) * 0 + 0.0, 0.054, 0.024, grip_w / 2)
    gb = bottom + 0.003 - 0.112
    with moving(b, MAG):
        b.box("accent", -0.078, -0.016, gb - 0.006 - mag_ext, gb, grip_w / 2 + 0.002)                                   # magazine floor plate
    with moving(b, MAG):  # the magazine body hides inside the grip until it is pulled out
        b.strip("metal", [(-0.022, bottom - 0.008), (-0.047, gb)], 0.030, grip_w / 2 - 0.004)
    if mag_ext:
        b.part = MAG
        b.box("metal", -0.080, -0.026, gb - mag_ext, gb + 0.002, grip_w / 2 - 0.003)
        b.part = 0
    trigger_group(b, 0.002, bottom + 0.003, length=0.040, drop=0.046)
    b.cyl("metal", "z", (0, top - 0.016, zf + barrel_out / 2 - 0.004), barrel_out + 0.016, 0.0058, segs=10)
    with moving(b, SLIDE):
        for sx in (-1, 1):  # notch rear sight
            b.box("dark", zr + 0.004, zr + 0.014, top, top + 0.007, 0.0028, xc=sx * 0.0048)
        b.box("dark", zr + 0.004, zr + 0.014, top, top + 0.0022, 0.0075)
        b.box("dark", zf - 0.025, zf - 0.015, top, top + 0.006, 0.0022)  # front blade
        if b.hi:
            b.box("accent", zf - 0.0256, zf - 0.0248, top + 0.0024, top + 0.005, 0.0011)  # sight dots
            for sx in (-1, 1):
                b.box("accent", zr + 0.0032, zr + 0.0042, top + 0.0028, top + 0.0054, 0.0011, xc=sx * 0.0048)
        serrations(b, zr + 0.006, zr + 0.050, bottom + 0.006, top - 0.005, xh, n=7)  # rear cocking grooves
        if b.hi:
            serrations(b, zf - 0.050, zf - 0.020, bottom + 0.006, top - 0.010, xh, n=4)
        port = min(0.05, slide_len * 0.28)
        ejection_port(b, zr + 0.060, zr + 0.060 + port, top - 0.020, top - 0.004, xh)
        if b.hi:
            b.box("metal", zr + 0.063, zr + 0.057 + port, top - 0.011, top - 0.005, 0.0006, xc=-xh - 0.0022)  # chamber hood
            b.box("metal", zr + 0.046, zr + 0.060, top - 0.014, top - 0.009, 0.0012, xc=-xh - 0.0008)  # extractor
        b.box("metal", zr + 0.004, zf - 0.016, top - 0.0030, top + 0.0004, 0.0045)  # slide top rib
    b.box("metal", zf - 0.032, zf - 0.006, bottom - 0.004, bottom + 0.006, xh - 0.003)  # recoil spring guide
    if b.hi:
        b.cyl("dark", "z", (0, bottom + 0.004, zf - 0.004), 0.010, 0.0038, segs=10)
        for z0, z1, y0, y1 in ((0.014, 0.042, bottom - 0.011, bottom - 0.005),  # slide stop
                               (zr + 0.014, zr + 0.034, bottom - 0.006, bottom + 0.000)):  # safety
            b.box("metal", z0, z1, y0, y1, 0.0013, xc=-xh + 0.0005)
            b.cyl("metal", "x", (-xh + 0.0002, (y0 + y1) / 2, z0 + 0.003), 0.0032, 0.0042, segs=10)
        b.cyl("metal", "x", (-grip_w / 2 - 0.001, bottom - 0.016, -0.004), 0.004, 0.0048, segs=12)  # magazine catch
        pin(b, 0.030, bottom - 0.004, xh - 0.002, 0.0026)
        pin(b, zr + 0.082, bottom - 0.008, xh - 0.002, 0.0026)
    muzzle(b, zf + barrel_out + 0.001, top - 0.016, 0.0072)
    mark = zr + 0.068 + min(0.05, slide_len * 0.28)
    with moving(b, SLIDE):
        stamp(b, mark, top - 0.0135, -xh, n=max(0, min(12, int((zf - 0.054 - mark) / 0.0032))))
    stamp(b, 0.012, bottom - 0.016, -xh + 0.002, n=6, h=0.002)
    if hammer:
        b.strip("metal", [(zr + 0.002, top - 0.018), (zr - 0.006, top - 0.008), (zr - 0.013, top + 0.002)], 0.006, 0.0038)
    if comp:
        b.box("accent", zf - 0.045, zf, top, top + 0.008, 0.009)
        if b.hi:
            for k in range(3):
                b.box("dark", zf - 0.040 + k * 0.012, zf - 0.034 + k * 0.012, top + 0.0075, top + 0.0088, 0.0055)
    return finish(b, zf + barrel_out, top - 0.016, (-xh - 0.002, top - 0.006, zr + 0.07))


# ---------------------------------------------------------------------- AK type

def ak(name, wood=True, barrel_end=0.80, brake=0.06, hg_len=0.26):
    b = Builder(name, WOOD if wood else POLY)
    b.prism("metal", [(-0.12, -0.012), (0.22, -0.012), (0.22, 0.062), (0.0, 0.074), (-0.12, 0.062)], -0.017, 0.017)
    b.prism("body", [(-0.12, 0.055), (-0.37, 0.046), (-0.37, -0.075), (-0.12, -0.026)], -0.02, 0.02)
    b.box("dark", -0.376, -0.37, -0.078, 0.049, 0.0215)
    grip(b, 0.012, -0.012, 0.100, 0.042, 0.018, 0.0155)
    trigger_group(b, 0.026, -0.012)
    magwell_mag(b, [(0.112, -0.008), (0.115, -0.040), (0.122, -0.072), (0.132, -0.103), (0.144, -0.133), (0.158, -0.161), (0.173, -0.189)]
                if b.hi else [(0.112, -0.008), (0.122, -0.07), (0.142, -0.13), (0.172, -0.188)], 0.032, 0.0155)
    b.prism("body", [(0.22, -0.020), (0.22 + hg_len, -0.016), (0.22 + hg_len, 0.040), (0.22, 0.042)], -0.0235, 0.0235)
    b.prism("body", [(0.24, 0.046), (0.22 + hg_len - 0.03, 0.046), (0.22 + hg_len - 0.03, 0.066), (0.24, 0.068)], -0.0185, 0.0185)
    b.cyl("metal", "z", (0, 0.062, (0.24 + 0.54) / 2), 0.30, 0.0100, segs=10)
    b.cyl("metal", "z", (0, 0.040, (0.22 + barrel_end) / 2), barrel_end - 0.22, 0.0087, segs=12)
    b.box("metal", 0.50, 0.54, 0.024, 0.088, 0.011)
    b.box("accent", 0.512, 0.52, 0.088, 0.104, 0.0025)
    b.cyl("accent", "z", (0, 0.040, barrel_end + brake / 2 - 0.01), brake, 0.0118, segs=12)
    b.box("accent", barrel_end - 0.005, barrel_end + brake - 0.015, 0.049, 0.054, 0.0125)
    b.box("accent", 0.15, 0.185, 0.074, 0.088, 0.012)
    with moving(b, SLIDE):
        b.box("metal", 0.05, 0.078, 0.042, 0.052, 0.0055, xc=-0.025)
    ejection_port(b, 0.02, 0.15, 0.040, 0.066, 0.017)                                                              # port on the left
    if b.hi:
        b.prism_z("metal", [(-0.016, 0.060), (0.016, 0.060), (0.016, 0.068), (0.0105, 0.077), (0, 0.0795), (-0.0105, 0.077), (-0.016, 0.068)],
                  -0.115, 0.165)  # rounded dust cover
        for z in (-0.075, -0.035, 0.005):
            b.prism_z("metal", [(-0.0166, 0.064), (0.0166, 0.064), (0.0166, 0.069), (0.011, 0.0788), (-0.011, 0.0788), (-0.0166, 0.069)], z, z + 0.006)
        b.strip("metal", [(-0.035, 0.016), (0.03, 0.022), (0.085, 0.034), (0.108, 0.048)], 0.0075, 0.0013, xc=-0.0184)  # selector lever
        b.cyl("metal", "x", (-0.0182, 0.018, -0.030), 0.004, 0.0065, segs=12)
        for z, y in ((-0.095, -0.002), (-0.095, 0.045), (-0.05, -0.002), (0.19, -0.002), (0.19, 0.050), (0.165, 0.008), (0.075, -0.004)):
            pin(b, z, y, 0.017, 0.0026)
        slot(b, 0.075, 0.180, -0.006, 0.006, -0.017)                                                   # receiver dimple
        b.box("dark", 0.028, 0.142, 0.045, 0.062, 0.0006, xc=-0.0176)
        with moving(b, SLIDE):
            b.cyl("metal", "z", (-0.0160, 0.054, 0.088), 0.100, 0.0062, segs=12)                      # bolt carrier in the port
            b.cyl("metal", "x", (-0.031, 0.047, 0.064), 0.014, 0.0052, segs=12)                       # charging handle knob
        b.octagon("metal", 0.22 + hg_len - 0.004, 0.22 + hg_len + 0.012, 0.012, 0.0255, 0.036)          # handguard retainer
        b.prism("metal", [(0.452, 0.030), (0.505, 0.030), (0.492, 0.072), (0.470, 0.072)], -0.0105, 0.0105)  # gas block
        b.cyl("metal", "z", (0, 0.022, (0.22 + barrel_end - 0.02) / 2), barrel_end - 0.24, 0.0027, segs=8)   # cleaning rod
        b.strip("body", [(0.235, -0.014), (0.29, -0.024), (0.36, -0.019), (0.22 + hg_len - 0.02, -0.014)], 0.012, 0.021)  # palm swell
        slot(b, 0.25, 0.22 + hg_len - 0.04, 0.004, 0.012, -0.0235)
        b.box("metal", -0.385, -0.375, -0.070, 0.045, 0.019)                                          # steel butt plate
        screws(b, [(-0.381, 0.028, -0.0195), (-0.381, -0.05, -0.0195)])
        sling_loop(b, -0.26, -0.052, -0.012)
        sling_loop(b, 0.485, 0.024, -0.010)
        for k in range(3):
            slot(b, barrel_end + brake * (0.08 + 0.24 * k), barrel_end + brake * (0.20 + 0.24 * k), 0.036, 0.046, -0.0116)
        muzzle(b, barrel_end + brake - 0.01, 0.040, 0.0112)
        for x in (-0.0203, 0.0203):  # lightening groove down both sides of the butt
            b.strip("dark", [(-0.168, 0.013), (-0.245, 0.006), (-0.325, -0.008)], 0.0058, 0.0006, xc=x)
            for z, y in ((-0.168, 0.013), (-0.325, -0.008)):
                b.cyl("dark", "x", (x, y, z), 0.0012, 0.0029, segs=10)
        b.strip("metal", [(-0.118, 0.0562), (-0.178, 0.0542)], 0.0036, 0.0075)                        # receiver tang
        b.strip("metal", [(-0.338, 0.0478), (-0.372, 0.0466)], 0.0036, 0.0185)                        # top of the butt plate
        for z, y in ((-0.137, 0.0578), (-0.165, 0.0569), (-0.357, 0.0490)):
            b.cyl("metal", "y", (0, y, z), 0.0018, 0.0036, segs=10)
            b.box("dark", z - 0.0005, z + 0.0005, y + 0.0007, y + 0.0012, 0.003)
        b.box("metal", -0.292, -0.252, -0.040, -0.022, 0.0009, xc=-0.0206)                            # swivel plate
        screw_head(b, -0.285, -0.031, -0.0214)
        screw_head(b, -0.259, -0.031, -0.0214)
        stamp(b, -0.215, -0.024, -0.0201, n=7)
        stamp(b, -0.092, 0.030, -0.0172, n=11)
    else:
        b.prism("metal", [(-0.12, 0.062), (0.0, 0.074), (0.22, 0.062), (0.22, 0.067), (0.0, 0.080), (-0.12, 0.067)], -0.014, 0.014)
    rear_sight(b, 0.18, 0.074, xh=0.011, h=0.016)
    front_sight(b, 0.515, 0.088, h=0.018, xh=0.009)
    vents(b, 0.235, 0.22 + hg_len - 0.045, 0.026, 0.036, 0.0235, n=5)                                              # handguard slots
    b.box("metal", 0.03, 0.036, -0.012, 0.0, 0.0175)                                                                # trigger guard rivet plate
    screws(b, [(-0.30, 0.03, -0.0205), (-0.30, -0.04, -0.0205), (0.05, 0.02, -0.0172), (0.14, 0.02, -0.0172)], "metal")
    b.cyl("metal", "x", (0, 0.062, -0.10), 0.040, 0.004, segs=8)                                                    # rear trunnion pin
    return finish(b, barrel_end + brake - 0.01, 0.040, (-0.018, 0.058, 0.02))


# ------------------------------------------------------------------ M4 / AR type

def m4(name, hg_len=0.30, barrel_end=0.78, supp=False, optic=None, mag_len=0.115, scope_zoom=False, stock_len=0.24):
    b = Builder(name, POLY)
    b.prism("metal", [(-0.11, -0.022), (0.13, -0.022), (0.13, 0.032), (-0.11, 0.032)], -0.0165, 0.0165)
    b.box("metal", 0.045, 0.105, -0.048, -0.022, 0.0165)
    b.prism("metal", [(-0.10, 0.032), (0.27, 0.032), (0.27, 0.078), (-0.10, 0.078)], -0.0165, 0.0165)
    rail(b, -0.07, 0.27, 0.078)
    grip(b, 0.008, -0.020, 0.100, 0.040, 0.022, 0.0165)
    trigger_group(b, 0.034, -0.022, length=0.052)
    mz = 0.062 + 0.0
    magwell_mag(b, [(mz - 0.005, -0.046), (mz + 0.006, -0.046 - mag_len * 0.55), (mz + 0.018, -0.046 - mag_len)], 0.027, 0.0135)
    b.cyl("metal", "z", (0, 0.030, -0.22), stock_len, 0.0165, segs=12)
    back = -0.15 - stock_len * 0.62
    if b.hi:  # collapsible stock: cheek piece, sloped toe and ribbed rubber pad
        b.prism("body", [(-0.150, 0.058), (back, 0.047), (back, 0.010), (-0.150, 0.008)], -0.0185, 0.0185)
        b.prism("body", [(back, 0.014), (back + stock_len * 0.36, 0.012), (back + stock_len * 0.13, -0.052), (back, -0.052)], -0.0165, 0.0165)
        b.box("dark", back - 0.009, back + 0.001, -0.054, 0.049, 0.0198)
        for k in range(7):
            y = -0.046 + k * 0.013
            b.box("dark", back - 0.0115, back - 0.0085, y, y + 0.006, 0.0185)
        slot(b, back + 0.020, back + 0.062, -0.002, 0.008, -0.0185)
        b.box("metal", back + 0.045, back + 0.095, -0.014, -0.006, 0.006)                                # release lever
        for x0 in (-0.0214, 0.0180):  # raised side panels of the cheek piece
            b.prism("body", [(-0.168, 0.046), (back + 0.016, 0.038), (back + 0.030, 0.018), (-0.182, 0.019)], x0, x0 + 0.0034)
        for k in range(8):  # ridges where the cheek rests
            z = -0.160 - k * 0.0165
            top_y = 0.058 - (-0.150 - z) / (-0.150 - back) * 0.011
            b.box("dark", z - 0.0062, z, top_y - 0.0004, top_y + 0.0012, 0.0118)
        sling_socket(b, back + 0.022, -0.027, -0.0166)
        screw_head(b, -0.176, 0.033, -0.0216)
        screw_head(b, back + 0.034, 0.028, -0.0216)
        stamp(b, -0.245, 0.0285, -0.0214, n=8)
        for z in (-0.165, -0.150):
            b.cyl("metal", "z", (0, 0.030, z), 0.006, 0.0192, segs=14)                                  # castle nut
        sling_loop(b, back + 0.035, -0.030, -0.010)
    else:
        b.prism("body", [(-0.15, 0.056), (back, 0.044), (back, -0.05), (-0.15, -0.012)], -0.0185, 0.0185)
        b.box("accent", back - 0.002, back + 0.004, -0.052, 0.046, 0.02)
    if b.hi:  # free float handguard: flat sided, full top rail, slots on three faces
        end = 0.22 + hg_len
        b.prism_z("body", [(-0.014, 0.012), (0.014, 0.012), (0.0245, 0.025), (0.0245, 0.058), (0.0165, 0.078), (-0.0165, 0.078),
                           (-0.0245, 0.058), (-0.0245, 0.025)], 0.232, end)
        b.octagon("metal", 0.215, 0.234, 0.045, 0.0252, 0.034)
        rail(b, 0.272, end, 0.078)
        count = max(2, int((end - 0.27) / 0.052))
        step = (end - 0.265) / count
        for k in range(count):
            z = 0.262 + k * step
            slot(b, z, z + step * 0.68, 0.036, 0.047, -0.0245)
            slot(b, z, z + step * 0.68, 0.036, 0.047, 0.0245)
            b.box("dark", z, z + step * 0.68, 0.0113, 0.0128, 0.0042)
        screws(b, [(0.245, 0.030, -0.0252), (0.245, 0.056, -0.0252), (end - 0.012, 0.030, -0.0247)])
    else:
        b.cyl("body", "z", (0, 0.040, 0.22 + hg_len / 2), hg_len, 0.0255, segs=12)
    b.cyl("metal", "z", (0, 0.040, (0.20 + barrel_end) / 2), barrel_end - 0.20, 0.0085, segs=12)
    if b.hi:  # A-frame front sight tower and bayonet lug
        f = barrel_end - 0.21
        b.prism("metal", [(f - 0.026, 0.047), (f + 0.022, 0.047), (f + 0.006, 0.101), (f - 0.006, 0.101)], -0.0075, 0.0075)
        b.box("dark", f - 0.006, f + 0.004, 0.058, 0.076, 0.0079)
        b.box("metal", f - 0.022, f + 0.016, 0.022, 0.034, 0.0055)
        sling_loop(b, f, 0.024, -0.009)
    else:
        b.box("metal", barrel_end - 0.22, barrel_end - 0.20, 0.032, 0.100, 0.0085)
    b.box("accent", barrel_end - 0.214, barrel_end - 0.208, 0.100, 0.112, 0.0022)
    mend = barrel_end
    if supp:
        suppressor(b, barrel_end - 0.01, 0.040, length=0.21, r=0.0215)
        mend = barrel_end + 0.20
    else:
        b.cyl("accent", "z", (0, 0.040, barrel_end + 0.025), 0.06, 0.0115, segs=12)
        mend = barrel_end + 0.055
        if b.hi:  # birdcage flash hider
            for k in range(3):
                b.box("dark", barrel_end + 0.012, barrel_end + 0.046, 0.0385 + (k - 1) * 0.0066, 0.0415 + (k - 1) * 0.0066, 0.0006,
                      xc=-0.0112 + abs(k - 1) * 0.0016)
            b.box("dark", barrel_end + 0.012, barrel_end + 0.046, 0.0508, 0.0518, 0.003)
            b.cyl("metal", "z", (0, 0.040, barrel_end - 0.008), 0.008, 0.0105, segs=14)
            muzzle(b, barrel_end + 0.055, 0.040, 0.0108)
    b.box("metal", -0.045, -0.025, 0.082, 0.104, 0.007)
    if optic == "reddot":
        b.prism("body", [(-0.01, 0.082), (0.075, 0.082), (0.075, 0.128), (-0.01, 0.128)], -0.0175, 0.0175)
        b.box("accent", 0.066, 0.075, 0.098, 0.124, 0.0135)
    if scope_zoom:
        scope(b, 0.08, 0.106, length=0.32)
    with moving(b, SLIDE):
        b.box("metal", 0.04, 0.07, 0.044, 0.054, 0.0055, xc=-0.024)
    ejection_port(b, -0.005, 0.075, 0.040, 0.066, 0.0165)                                                          # port with dust cover
    b.box("dark", -0.10, 0.128, 0.0305, 0.0335, 0.0167)                                                            # upper/lower split line
    if b.hi:
        with moving(b, SLIDE):
            b.box("metal", 0.000, 0.070, 0.045, 0.061, 0.0006, xc=-0.0181)                                      # bolt carrier in the port
            for k in range(3):
                b.box("dark", 0.040 + k * 0.007, 0.043 + k * 0.007, 0.048, 0.058, 0.0004, xc=-0.0189)
        b.strip("body", [(-0.004, 0.034), (0.074, 0.034)], 0.010, 0.0012, xc=-0.0195)                           # open dust cover
        b.cyl("metal", "z", (-0.0192, 0.0388, 0.035), 0.078, 0.0018, segs=8)
        b.prism("metal", [(-0.020, 0.040), (-0.004, 0.040), (-0.004, 0.064), (-0.012, 0.064)], -0.0225, -0.0162)  # brass deflector
        for z, y in ((-0.092, -0.004), (0.116, -0.008)):
            pin(b, z, y, 0.0165, 0.0038)
        b.strip("metal", [(-0.030, 0.006), (-0.008, -0.002)], 0.0062, 0.0013, xc=-0.0184)                      # selector
        b.cyl("metal", "x", (-0.0180, 0.006, -0.030), 0.0042, 0.0062, segs=12)
        for k in range(3):                                                                                    # selector and maker marks
            b.box("accent", -0.046 + k * 0.007, -0.043 + k * 0.007, 0.018, 0.0196, 0.0003, xc=-0.0168)
            b.box("accent", 0.056 + k * 0.013, 0.065 + k * 0.013, -0.034, -0.0322, 0.0003, xc=-0.0168)
        b.strip("metal", [(0.028, -0.046), (0.104, -0.048)], 0.006, 0.0176)                                     # magwell lip
        stamp(b, 0.054, -0.030, -0.0167, n=10, mat="accent")
        stamp(b, 0.130, 0.060, -0.0166, n=9)
    b.box("accent", -0.095, -0.086, 0.005, 0.030, 0.0172)                                                          # forward assist
    b.box("metal", 0.08, 0.125, 0.010, 0.024, 0.0173)                                                              # magwell flare
    b.box("metal", -0.003, 0.012, -0.004, 0.012, 0.0042, xc=-0.0185)                                               # mag release button
    b.cyl("accent", "x", (0, 0.024, -0.06), 0.040, 0.0048, segs=8)                                                 # charging handle latch
    vents(b, 0.235, 0.20 + hg_len, 0.050, 0.060, 0.0255, n=6)
    vents(b, 0.235, 0.20 + hg_len, 0.020, 0.030, 0.0255, n=6)
    if not optic and not scope_zoom:
        rear_sight(b, -0.04, 0.078, xh=0.0075, h=0.020)
        front_sight(b, barrel_end - 0.21, 0.100, h=0.0, xh=0.008)
    b.box("metal", barrel_end - 0.095, barrel_end - 0.075, 0.030, 0.052, 0.0105)                                    # gas block
    screws(b, [(-0.09, 0.0, -0.0172), (-0.06, 0.0, -0.0172), (0.02, 0.058, -0.0172)], "accent")
    return finish(b, mend, 0.040, (-0.018, 0.052, 0.04))


# ------------------------------------------------------------------- bullpup

def bullpup(name):
    b = Builder(name, OLIVE)
    b.prism("body", [(-0.30, 0.060), (-0.30, -0.040), (0.0, -0.035), (0.20, -0.030), (0.34, -0.020), (0.34, 0.070), (0.0, 0.084)], -0.0255, 0.0255)
    b.prism("metal", [(-0.02, 0.076), (0.28, 0.070), (0.28, 0.090), (-0.02, 0.092)], -0.016, 0.016)
    b.box("dark", -0.306, -0.30, -0.042, 0.062, 0.0265)
    grip(b, 0.015, -0.034, 0.098, 0.040, 0.020, 0.016)
    trigger_group(b, 0.034, -0.034, length=0.052)
    magwell_mag(b, [(-0.092, -0.030), (-0.098, -0.095), (-0.108, -0.18)], 0.030, 0.0145)
    b.prism("body", [(0.17, -0.034), (0.34, -0.030), (0.34, 0.035), (0.17, 0.040)], -0.0275, 0.0275)
    b.cyl("metal", "z", (0, 0.040, 0.48), 0.28, 0.0090, segs=12)
    b.cyl("accent", "z", (0, 0.040, 0.64), 0.07, 0.0115, segs=12)
    rail(b, -0.02, 0.26, 0.092)
    b.prism("body", [(0.0, 0.096), (0.13, 0.096), (0.13, 0.142), (0.0, 0.142)], -0.0195, 0.0195)
    b.cyl("accent", "z", (0, 0.119, 0.134), 0.006, 0.0175, segs=12)
    b.box("metal", 0.30, 0.325, 0.092, 0.108, 0.006)
    with moving(b, SLIDE):
        b.box("metal", 0.04, 0.07, 0.052, 0.062, 0.0055, xc=-0.026)
    if b.hi:
        muzzle(b, 0.675, 0.040, 0.011)
        b.lathe("glass", [(0.0172, 0.1372), (0.010, 0.1385), (0, 0.139)], (0, 0.119, 0), "z", segs=16, smooth=True)
        b.cyl("metal", "x", (-0.022, 0.119, 0.05), 0.007, 0.009, segs=12)
        b.box("dark", -0.20, -0.11, 0.024, 0.052, 0.0006, xc=-0.0258)                                           # ejection port
        for k in range(5):
            slot(b, 0.19 + k * 0.028, 0.203 + k * 0.028, -0.014, 0.018, -0.0275)
            b.box("dark", 0.648 + k * 0.004, 0.650 + k * 0.004, 0.0505, 0.052, 0.004)
        slot(b, -0.28, -0.20, -0.012, -0.004, -0.0255)
        for z, y in ((-0.255, 0.034), (-0.05, -0.014), (0.10, 0.050), (0.30, 0.052)):
            pin(b, z, y, 0.0255, 0.0038)
        sling_loop(b, -0.26, -0.040, -0.016)
    return finish(b, 0.675, 0.040, (-0.027, 0.060, 0.08))


# -------------------------------------------------------------------- SMGs

def smg_hornet(name):
    b = Builder(name, POLY)
    b.prism("metal", [(-0.15, -0.006), (0.19, -0.006), (0.19, 0.062), (-0.15, 0.062)], -0.021, 0.021)
    b.prism("body", [(-0.15, 0.052), (-0.34, 0.042), (-0.34, -0.062), (-0.15, -0.012)], -0.02, 0.02)
    b.box("dark", -0.346, -0.34, -0.064, 0.044, 0.021)
    grip(b, 0.018, -0.006, 0.098, 0.040, 0.018, 0.0165)
    trigger_group(b, 0.030, -0.006)
    magwell_mag(b, [(0.078, -0.004), (0.082, -0.075), (0.098, -0.138), (0.124, -0.185)], 0.027, 0.0125)
    b.prism("body", [(0.10, -0.024), (0.27, -0.020), (0.27, 0.040), (0.10, 0.044)], -0.0255, 0.0255)
    b.cyl("metal", "z", (0, 0.034, 0.30), 0.22, 0.0125, segs=12)
    b.cyl("accent", "z", (0, 0.034, 0.415), 0.02, 0.0145, segs=12)
    b.box("accent", 0.385, 0.395, 0.044, 0.062, 0.003)
    b.cyl("accent", "z", (0, 0.070, -0.12), 0.025, 0.014, segs=10)
    if b.hi:
        muzzle(b, 0.425, 0.034, 0.0138)
        b.box("dark", 0.02, 0.115, 0.030, 0.052, 0.0006, xc=-0.0214)
        for k in range(5):
            slot(b, 0.115 + k * 0.031, 0.132 + k * 0.031, 0.004, 0.030, -0.0255)
        for z, y in ((-0.12, 0.012), (0.085, 0.012), (0.16, 0.052)):
            pin(b, z, y, 0.021)
        sling_loop(b, -0.27, -0.040, -0.012)
    with moving(b, SLIDE):
        b.box("metal", 0.03, 0.058, 0.040, 0.050, 0.0055, xc=-0.024)
    return finish(b, 0.425, 0.034, (-0.022, 0.050, 0.02))


def smg_wasp(name):
    b = Builder(name, POLY)
    b.prism("metal", [(-0.06, 0.0), (0.23, 0.0), (0.23, 0.066), (-0.06, 0.066)], -0.021, 0.021)
    b.box("body", -0.02, 0.10, 0.066, 0.076, 0.016)
    grip(b, 0.0, 0.0, 0.150, 0.046, 0.0, 0.0185, "metal")
    with moving(b, MAG):
        b.box("accent", -0.052, 0.0, -0.158, -0.150, 0.020)
    trigger_group(b, 0.026, 0.0, length=0.046, drop=0.044)
    b.cyl("metal", "z", (0, 0.034, 0.275), 0.10, 0.0105, segs=10)
    for sx in (-0.018, 0.018):
        b.cyl("metal", "z", (sx, 0.045, -0.19), 0.26, 0.0032, segs=6)
    b.box("dark", -0.322, -0.314, 0.0, 0.088, 0.021)
    b.box("accent", 0.255, 0.265, 0.066, 0.082, 0.003)
    b.box("accent", -0.054, -0.044, 0.066, 0.078, 0.008)
    if b.hi:
        muzzle(b, 0.325, 0.034, 0.0118)
        b.cyl("dark", "z", (0, 0.034, 0.236), 0.012, 0.016, segs=14)
        b.box("dark", 0.04, 0.12, 0.030, 0.052, 0.0006, xc=-0.0214)
        with moving(b, SLIDE):
            b.cyl("metal", "y", (0, 0.073, 0.14), 0.008, 0.008, segs=12)
        for z, y in ((-0.03, 0.014), (0.19, 0.014), (0.19, 0.052)):
            pin(b, z, y, 0.021)
    return finish(b, 0.325, 0.034, (-0.022, 0.05, 0.02))


def smg_badger(name):
    b = Builder(name, POLY)
    b.prism("body", [(-0.20, 0.060), (-0.20, -0.028), (0.02, -0.030), (0.22, -0.020), (0.22, 0.072), (-0.04, 0.078)], -0.0245, 0.0245)
    rail(b, -0.06, 0.22, 0.078, 0.0095)
    b.prism("body", [(-0.20, 0.052), (-0.20 - 0.14, 0.042), (-0.34, -0.060), (-0.20, -0.028)], -0.019, 0.019)
    b.box("dark", -0.346, -0.34, -0.062, 0.044, 0.02)
    grip(b, 0.010, -0.028, 0.098, 0.040, 0.020, 0.0165)
    trigger_group(b, 0.030, -0.028)
    magwell_mag(b, [(0.070, -0.026), (0.074, -0.18)], 0.034, 0.0145, "body")
    b.cyl("metal", "z", (0, 0.036, 0.31), 0.18, 0.0105, segs=12)
    b.cyl("accent", "z", (0, 0.036, 0.405), 0.018, 0.0125, segs=12)
    b.box("accent", 0.10, 0.108, 0.078, 0.090, 0.006)
    if b.hi:
        muzzle(b, 0.414, 0.036, 0.012)
        b.box("dark", -0.02, 0.06, 0.040, 0.060, 0.0006, xc=-0.0248)
        for k in range(4):
            slot(b, 0.09 + k * 0.03, 0.105 + k * 0.03, 0.006, 0.050, -0.0245)
        for z, y in ((-0.16, 0.02), (-0.02, -0.012), (0.19, 0.0)):
            pin(b, z, y, 0.0245)
    with moving(b, SLIDE):
        b.box("metal", 0.0, 0.03, 0.044, 0.054, 0.0055, xc=-0.026)
    return finish(b, 0.414, 0.036, (-0.025, 0.056, 0.0))


def smg_lynx(name):
    b = Builder(name, POLY)
    b.prism("body", [(-0.13, 0.070), (-0.13, -0.034), (0.02, -0.040), (0.30, -0.020), (0.30, 0.085), (-0.05, 0.100)], -0.03, 0.03)
    b.box("accent", -0.09, 0.26, 0.086, 0.110, 0.027)
    rail(b, -0.07, 0.24, 0.110, 0.0095)
    grip(b, 0.020, -0.038, 0.090, 0.040, 0.012, 0.0155)
    b.box("body", 0.045, 0.075, -0.04, 0.02, 0.0155)
    trigger_group(b, 0.074, -0.034, length=0.06, drop=0.04)
    b.cyl("metal", "z", (0, 0.040, 0.36), 0.12, 0.0085, segs=10)
    b.cyl("accent", "z", (0, 0.040, 0.425), 0.016, 0.011, segs=10)
    b.box("accent", -0.135, -0.13, -0.036, 0.072, 0.0305)
    if b.hi:
        muzzle(b, 0.433, 0.040, 0.0105)
        b.box("dark", -0.02, 0.07, 0.048, 0.072, 0.0006, xc=-0.0303)
        for k in range(5):
            slot(b, 0.12 + k * 0.032, 0.136 + k * 0.032, 0.020, 0.052, -0.030)
        for z, y in ((-0.10, 0.02), (0.02, -0.02), (0.26, 0.02)):
            pin(b, z, y, 0.030)
    with moving(b, SLIDE):
        b.box("metal", -0.01, 0.02, 0.060, 0.070, 0.005, xc=-0.03)
    return finish(b, 0.433, 0.040, (-0.031, 0.065, 0.0))


def smg_mantis(name):
    b = Builder(name, POLY)
    b.prism("metal", [(-0.10, -0.008), (0.21, -0.008), (0.21, 0.064), (-0.10, 0.064)], -0.0195, 0.0195)
    b.prism("body", [(0.12, -0.024), (0.30, -0.020), (0.30, 0.046), (0.12, 0.052)], -0.0235, 0.0235)
    rail(b, -0.07, 0.30, 0.064, 0.0095)
    b.box("body", -0.30, -0.10, 0.02, 0.058, 0.004, xc=0.025)
    b.box("body", -0.30, -0.10, 0.02, 0.058, 0.004, xc=-0.025)
    b.box("dark", -0.306, -0.298, -0.03, 0.060, 0.0285)
    grip(b, 0.015, -0.008, 0.095, 0.040, 0.018, 0.0155)
    trigger_group(b, 0.030, -0.008)
    b.box("body", 0.19, 0.225, -0.095, -0.020, 0.0125)
    magwell_mag(b, [(0.068, -0.006), (0.072, -0.09), (0.082, -0.155)], 0.028, 0.0125)
    b.cyl("metal", "z", (0, 0.036, 0.34), 0.20, 0.0095, segs=10)
    suppressor(b, 0.34, 0.036, length=0.17, r=0.0195)
    if b.hi:
        b.box("dark", 0.02, 0.11, 0.030, 0.052, 0.0006, xc=-0.0198)
        for k in range(5):
            slot(b, 0.135 + k * 0.032, 0.152 + k * 0.032, 0.004, 0.034, -0.0235)
        for z, y in ((-0.07, 0.014), (0.09, 0.012), (0.20, 0.052)):
            pin(b, z, y, 0.0195)
    return finish(b, 0.51, 0.036, (-0.021, 0.056, 0.02))


# ----------------------------------------------------------------- snipers

def longbow(name):
    b = Builder(name, WOOD)
    b.prism("body", [(-0.38, 0.034), (-0.38, -0.075), (-0.12, -0.048), (-0.05, -0.02), (-0.05, 0.045), (-0.14, 0.050)], -0.021, 0.021)
    b.prism("body", [(-0.06, 0.0), (0.06, 0.0), (0.08, -0.045), (0.0, -0.10), (-0.06, -0.10)], -0.019, 0.019)
    b.prism("body", [(-0.06, -0.03), (0.52, -0.03), (0.52, 0.028), (-0.06, 0.028)], -0.0195, 0.0195)
    b.box("dark", -0.386, -0.38, -0.077, 0.036, 0.0225)
    b.box("metal", -0.05, 0.22, 0.020, 0.060, 0.0165)
    b.cyl("metal", "z", (0, 0.040, 0.59), 0.74, 0.0108, 0.0085, segs=12)
    b.cyl("accent", "z", (0, 0.040, 0.975), 0.05, 0.0105, segs=10)
    with moving(b, SLIDE):
        b.cyl("metal", "x", (-0.040, 0.045, -0.002), 0.050, 0.0042, segs=8)
    with moving(b, SLIDE):
        if b.hi:
            b.ball("metal", (-0.070, 0.045, -0.002), 0.0105)
        else:
            b.cyl("accent", "x", (-0.068, 0.045, -0.002), 0.014, 0.0095, segs=10)
    if b.hi:
        muzzle(b, 1.0, 0.040, 0.0102)
        b.box("dark", -0.01, 0.075, 0.040, 0.056, 0.0006, xc=-0.0168)                                          # loading port
        with moving(b, SLIDE):
            b.cyl("metal", "z", (-0.0158, 0.048, 0.045), 0.085, 0.0055, segs=10)
        bipod(b, 0.47, -0.030)
        sling_loop(b, -0.27, -0.062, -0.012)
        b.box("dark", -0.395, -0.385, -0.076, 0.035, 0.0215)
        for k in range(8):
            slot(b, 0.20 + k * 0.035, 0.215 + k * 0.035, -0.012, 0.010, -0.0195, "body")
        for z, y in ((-0.02, 0.028), (0.10, 0.028), (0.19, 0.028)):
            pin(b, z, y, 0.0165)
        b.prism("dark", [(-0.335, 0.026), (-0.176, 0.037), (-0.180, 0.054), (-0.325, 0.045)], -0.0226, 0.0226)     # leather cheek pad
        for k in range(9):  # stitches round the pad
            z = -0.322 + k * 0.017
            y = 0.030 + (z + 0.335) * 0.069
            b.box("accent", z, z + 0.007, y + 0.0004, y + 0.0018, 0.0003, xc=-0.0229)
            b.box("accent", z, z + 0.007, y + 0.0138, y + 0.0152, 0.0003, xc=-0.0229)
        for row in range(6):  # cut checkering on the wrist of the stock
            for col in range(6):
                z = -0.046 + col * 0.0105 + (0.005 if row % 2 else 0.0)
                y = -0.028 - row * 0.0095
                b.box("dark", z - 0.0017, z + 0.0017, y - 0.0017, y + 0.0017, 0.0004, xc=-0.0192)
        sling_socket(b, -0.345, -0.040, -0.0212)
        butt_ridges(b, -0.395, -0.075, 0.033, 0.021)
        stamp(b, 0.10, 0.044, -0.0165, n=12)
    trigger_group(b, 0.010, -0.0, length=0.05, drop=0.046)
    with moving(b, MAG):
        b.box("metal", 0.04, 0.12, -0.048, -0.002, 0.012)
    scope(b, 0.09, 0.098, length=0.34)
    return finish(b, 1.0, 0.040, (-0.02, 0.05, 0.0))


def marksman(name):
    return m4(name, hg_len=0.42, barrel_end=0.96, supp=False, scope_zoom=True, mag_len=0.15, stock_len=0.26)


def osprey(name):
    b = Builder(name, OLIVE)
    b.prism("body", [(-0.42, 0.040), (-0.42, -0.085), (-0.10, -0.050), (-0.04, -0.02), (-0.04, 0.055), (-0.16, 0.060)], -0.025, 0.025)
    b.box("dark", -0.428, -0.42, -0.087, 0.042, 0.0265)
    b.prism("metal", [(-0.04, -0.01), (0.34, -0.01), (0.34, 0.072), (-0.04, 0.072)], -0.021, 0.021)
    rail(b, -0.02, 0.34, 0.072, 0.012)
    grip(b, 0.02, -0.010, 0.100, 0.042, 0.016, 0.0165)
    trigger_group(b, 0.040, -0.010, length=0.05)
    with moving(b, MAG):
        b.box("accent", 0.09, 0.19, -0.10, -0.010, 0.0225)
    b.cyl("metal", "z", (0, 0.045, 0.68), 0.70, 0.0165, 0.0135, segs=14)
    b.cyl("accent", "z", (0, 0.045, 1.075), 0.11, 0.0235, segs=14)
    b.box("accent", 1.03, 1.12, 0.042, 0.050, 0.030)
    if b.hi:
        muzzle(b, 1.13, 0.045, 0.0215, bore=0.36)
        for z in (1.045, 1.075):
            slot(b, z, z + 0.018, 0.034, 0.042, -0.0232)
        for k in range(3):  # flutes down the barrel
            slot(b, 0.46, 0.98, 0.0405 + (k - 1) * 0.0085, 0.0435 + (k - 1) * 0.0085, -0.0142 + abs(k - 1) * 0.0024)
        b.box("body", -0.34, -0.16, 0.052, 0.078, 0.020)                                                       # cheek rest
        for z in (-0.30, -0.20):
            b.cyl("metal", "y", (0, 0.055, z), 0.02, 0.004, segs=8)
        for k in range(6):
            slot(b, 0.38 + k * 0.065, 0.42 + k * 0.065, -0.008, 0.010, -0.0225)
        b.box("dark", -0.445, -0.427, -0.088, 0.040, 0.026)
        b.box("dark", -0.338, -0.198, -0.050, -0.002, 0.0017, xc=-0.0262)                                       # spare round carrier
        for k in range(5):
            z = -0.322 + k * 0.027
            standing_round(b, -0.0342, -0.052, z)
            b.box("dark", z - 0.0082, z + 0.0082, -0.036, -0.020, 0.0074, xc=-0.0342)                            # elastic loop
        for z in (-0.335, -0.201):
            screw_head(b, z, -0.008, -0.0281)
        for z in (-0.30, -0.20):  # cheek height knobs
            b.cyl("metal", "x", (-0.0222, 0.063, z), 0.0055, 0.0072, segs=14)
            b.cyl("dark", "x", (-0.0254, 0.063, z), 0.0012, 0.0036, segs=10)
        for k in range(9):  # grooves along the top of the cheek rest
            z = -0.325 + k * 0.018
            b.box("dark", z, z + 0.006, 0.0776, 0.0792, 0.0135)
        butt_ridges(b, -0.445, -0.086, 0.038, 0.0245)
        sling_socket(b, -0.385, -0.052, -0.0252)
        sling_socket(b, 0.74, 0.0, -0.0227)
        stamp(b, 0.205, 0.048, -0.021, n=14)
        for z, y in ((-0.12, 0.030), (-0.12, -0.022), (0.37, 0.020), (0.77, 0.020), (0.37, -0.022), (0.77, -0.022)):
            screw_head(b, z, y, -0.0252 if z < 0 else -0.0227)
        with moving(b, SLIDE):
            b.ball("metal", (-0.096, 0.058, 0.02), 0.012)
        for z, y in ((0.02, 0.01), (0.16, 0.01), (0.30, 0.01), (0.30, 0.055)):
            pin(b, z, y, 0.021)
    b.box("body", 0.34, 0.80, -0.030, 0.030, 0.0225)
    with moving(b, SLIDE):
        b.cyl("metal", "x", (-0.046, 0.058, 0.02), 0.07, 0.0052, segs=8)
    with moving(b, SLIDE):
        b.cyl("accent", "x", (-0.086, 0.058, 0.02), 0.020, 0.0115, segs=10)
    for sx in (-0.045, 0.045):
        b.strip("metal", [(0.55, -0.025), (0.66, -0.17)], 0.010, 0.0045, xc=sx)
        b.box("accent", 0.655, 0.685, -0.176, -0.165, 0.0085, xc=sx)
    scope(b, 0.13, 0.112, length=0.40, r=0.0185, bell=0.031)
    return finish(b, 1.13, 0.045, (-0.022, 0.06, 0.02))


# ---------------------------------------------------------------- shotguns

def shotgun_pump(name):
    b = Builder(name, WOOD)
    b.prism("body", [(-0.40, 0.040), (-0.40, -0.075), (-0.10, -0.045), (-0.04, -0.02), (-0.04, 0.048), (-0.14, 0.054)], -0.021, 0.021)
    b.box("dark", -0.406, -0.40, -0.077, 0.042, 0.0225)
    b.prism("metal", [(-0.05, -0.02), (0.18, -0.02), (0.18, 0.060), (-0.05, 0.060)], -0.0195, 0.0195)
    grip(b, 0.0, -0.018, 0.05, 0.042, 0.0, 0.0155)
    trigger_group(b, 0.020, -0.018, length=0.05, drop=0.034)
    b.cyl("metal", "z", (0, 0.046, 0.50), 0.66, 0.0125, segs=12)
    b.cyl("metal", "z", (0, 0.016, 0.40), 0.46, 0.0115, segs=10)
    with moving(b, PUMP):
        b.prism("body", [(0.22, 0.0), (0.44, 0.0), (0.44, 0.034), (0.22, 0.034)], -0.0265, 0.0265)
        serrations(b, 0.235, 0.425, 0.004, 0.030, 0.0265, n=8)
    b.cyl("accent", "z", (0, 0.016, 0.64), 0.012, 0.0125, segs=10)
    b.box("accent", 0.80, 0.806, 0.058, 0.068, 0.003)
    b.cyl("metal", "z", (0, 0.046, 0.835), 0.04, 0.0140, segs=12)
    if b.hi:
        muzzle(b, 0.855, 0.046, 0.0135, bore=0.7)
        b.box("dark", 0.015, 0.105, 0.028, 0.050, 0.0006, xc=-0.0198)                                          # ejection port
        b.box("dark", 0.03, 0.14, -0.0215, -0.020, 0.012)                                                      # loading gate
        for k in range(5):                                                                                     # side saddle shells
            z = -0.035 + k * 0.026
            b.cyl("shell", "y", (-0.0268, 0.018, z), 0.052, 0.0095, segs=10)
            b.cyl("brass", "y", (-0.0268, -0.012, z), 0.012, 0.0102, segs=10)
            b.cyl("copper", "y", (-0.0268, -0.0185, z), 0.002, 0.0032, segs=8)
        b.box("dark", -0.040, 0.100, 0.002, 0.014, 0.0012, xc=-0.0372)
        b.ball("accent", (0, 0.068, 0.79), 0.004, segs=8)
        for z in (0.56, 0.62):
            b.octagon("metal", z, z + 0.012, 0.031, 0.016, 0.032)                                             # barrel clamps
        sling_loop(b, -0.28, -0.052, -0.010)
        for z, y in ((-0.02, 0.045), (0.14, 0.0)):
            pin(b, z, y, 0.0195)
        butt_ridges(b, -0.406, -0.073, 0.038, 0.022)
        stamp(b, 0.118, 0.036, -0.0196, n=10)
        screw_head(b, -0.32, -0.020, -0.0212)
        screw_head(b, -0.16, 0.022, -0.0212)
    with moving(b, SLIDE):
        b.box("metal", 0.01, 0.04, 0.045, 0.055, 0.0055, xc=-0.021)
    return finish(b, 0.855, 0.046, (-0.022, 0.044, 0.05))


def shotgun_auto(name):
    b = Builder(name, POLY)
    b.prism("body", [(-0.38, 0.044), (-0.38, -0.070), (-0.10, -0.042), (-0.04, -0.02), (-0.04, 0.052), (-0.14, 0.056)], -0.02, 0.02)
    b.box("dark", -0.386, -0.38, -0.072, 0.046, 0.0215)
    b.prism("metal", [(-0.05, -0.02), (0.26, -0.02), (0.26, 0.064), (-0.05, 0.064)], -0.0215, 0.0215)
    rail(b, -0.04, 0.26, 0.064, 0.0095)
    grip(b, 0.0, -0.018, 0.092, 0.040, 0.018, 0.0155)
    trigger_group(b, 0.024, -0.018, length=0.05, drop=0.040)
    b.cyl("metal", "z", (0, 0.046, 0.50), 0.50, 0.0125, segs=12)
    b.cyl("metal", "z", (0, 0.020, 0.44), 0.36, 0.0118, segs=10)
    b.prism("body", [(0.26, 0.002), (0.46, 0.002), (0.46, 0.036), (0.26, 0.036)], -0.0265, 0.0265)
    b.cyl("accent", "z", (0, 0.020, 0.625), 0.012, 0.0128, segs=10)
    b.cyl("accent", "z", (0, 0.046, 0.77), 0.05, 0.0145, segs=12)
    b.box("accent", 0.70, 0.706, 0.058, 0.068, 0.003)
    if b.hi:
        muzzle(b, 0.795, 0.046, 0.014, bore=0.68)
        b.box("dark", 0.03, 0.13, 0.034, 0.056, 0.0006, xc=-0.0219)
        for k in range(5):
            slot(b, 0.28 + k * 0.035, 0.30 + k * 0.035, 0.008, 0.030, -0.0265)
        for k in range(3):
            b.box("dark", 0.755 + k * 0.012, 0.761 + k * 0.012, 0.058, 0.0605, 0.006)
        for z, y in ((-0.02, 0.01), (0.22, 0.01)):
            pin(b, z, y, 0.0215)
        butt_ridges(b, -0.386, -0.068, 0.042, 0.021)
        stamp(b, 0.145, 0.040, -0.0216, n=11)
        sling_socket(b, -0.33, -0.034, -0.0203)
    with moving(b, SLIDE):
        b.box("metal", 0.05, 0.085, 0.048, 0.058, 0.0055, xc=-0.024)
    return finish(b, 0.795, 0.046, (-0.023, 0.055, 0.1))


def shotgun_double(name):
    b = Builder(name, WOOD)
    b.prism("body", [(-0.30, 0.040), (-0.30, -0.070), (-0.09, -0.042), (-0.03, -0.018), (-0.03, 0.050), (-0.12, 0.054)], -0.021, 0.021)
    b.box("dark", -0.306, -0.30, -0.072, 0.042, 0.0225)
    b.prism("metal", [(-0.03, -0.012), (0.12, -0.012), (0.12, 0.052), (-0.03, 0.052)], -0.0215, 0.0215)
    grip(b, 0.0, -0.012, 0.04, 0.042, 0.0, 0.0155)
    trigger_group(b, 0.018, -0.012, length=0.045, drop=0.030)
    for sx in (-0.0135, 0.0135):
        b.cyl("metal", "z", (sx, 0.040, 0.31), 0.38, 0.0135, segs=12)
        b.cyl("accent", "z", (sx, 0.040, 0.505), 0.010, 0.0145, segs=12)
    b.box("accent", 0.12, 0.505, 0.052, 0.058, 0.004)
    b.prism("body", [(0.12, 0.0), (0.30, 0.0), (0.30, 0.030), (0.12, 0.030)], -0.0275, 0.0275)
    b.box("accent", 0.495, 0.50, 0.054, 0.062, 0.003)
    b.box("metal", -0.03, 0.0, 0.052, 0.060, 0.008)
    if b.hi:
        for sx in (-0.0135, 0.0135):
            muzzle(b, 0.51, 0.040, 0.0132, x=sx, bore=0.72)
        b.ball("accent", (0, 0.062, 0.497), 0.0038, segs=8)
        b.strip("metal", [(-0.005, 0.054), (-0.035, 0.056)], 0.005, 0.004)                                     # opening lever
        for z in (0.0, 0.075):
            pin(b, z, 0.006, 0.0215, 0.004)
        slot(b, 0.0, 0.10, 0.024, 0.028, -0.0215, "accent")
        stamp(b, 0.02, 0.036, -0.0216, n=12)
        butt_ridges(b, -0.306, -0.068, 0.038, 0.022)
    return finish(b, 0.51, 0.040, (-0.021, 0.05, 0.05))


# --------------------------------------------------------------------- LMG

def lmg(name):
    b = Builder(name, POLY)
    b.prism("metal", [(-0.14, -0.024), (0.32, -0.024), (0.32, 0.084), (-0.14, 0.084)], -0.0285, 0.0285)
    b.box("metal", 0.0, 0.26, 0.084, 0.100, 0.0245)
    b.prism("body", [(-0.14, 0.060), (-0.40, 0.050), (-0.40, -0.082), (-0.14, -0.030)], -0.0215, 0.0215)
    b.box("dark", -0.406, -0.40, -0.084, 0.052, 0.0225)
    grip(b, 0.018, -0.024, 0.100, 0.042, 0.018, 0.0165)
    trigger_group(b, 0.034, -0.024)
    with moving(b, MAG):
        b.prism("accent", [(0.06, -0.024), (0.20, -0.024), (0.20, -0.14), (0.06, -0.14)], -0.045, 0.045)
    with moving(b, MAG):
        b.box("metal", 0.06, 0.20, -0.145, -0.14, 0.046)
    b.cyl("metal", "z", (0, 0.046, 0.55), 0.46, 0.0118, segs=12)
    b.cyl("body", "z", (0, 0.046, 0.43), 0.27, 0.0245, segs=12)
    b.cyl("accent", "z", (0, 0.046, 0.805), 0.075, 0.0150, segs=12)
    b.box("metal", 0.02, 0.05, 0.100, 0.150, 0.006)
    b.box("metal", 0.22, 0.25, 0.100, 0.150, 0.006)
    b.box("metal", 0.02, 0.25, 0.150, 0.158, 0.008)
    for sx in (-0.022, 0.022):
        b.strip("metal", [(0.52, -0.01), (0.62, -0.03)], 0.008, 0.004, xc=sx)
    b.box("accent", 0.52, 0.535, 0.078, 0.096, 0.0025)
    b.box("accent", 0.06, 0.09, 0.104, 0.112, 0.012)
    if b.hi:
        muzzle(b, 0.845, 0.046, 0.0145)
        for k in range(7):  # heat shield holes
            slot(b, 0.315 + k * 0.034, 0.332 + k * 0.034, 0.038, 0.054, -0.0243)
        with moving(b, MAG):
            for k in range(9):  # belt climbing into the feed tray
                y = -0.020 + k * 0.0125
                b.cartridge(-0.034 - 0.004 * min(k, 4) / 4, y, 0.135, r=0.0052, length=0.074)
                b.box("metal", 0.118, 0.130, y - 0.0028, y + 0.0028, 0.0058, xc=-0.034 - 0.004 * min(k, 4) / 4)  # link
        bipod(b, 0.58, 0.032, length=0.13)
        b.box("dark", -0.03, 0.09, 0.040, 0.060, 0.0006, xc=-0.0288)
        for z, y in ((-0.11, 0.0), (0.02, 0.07), (0.28, 0.0), (0.28, 0.07)):
            pin(b, z, y, 0.0285, 0.0042)
        sling_loop(b, -0.28, -0.055, -0.012)
        butt_ridges(b, -0.406, -0.080, 0.048, 0.022)
        sling_socket(b, -0.36, -0.040, -0.0217)
        stamp(b, -0.09, 0.066, -0.0286, n=13)
        for z, y in ((-0.17, 0.040), (-0.36, 0.034), (0.30, 0.010), (-0.12, -0.012)):
            screw_head(b, z, y, -0.0218 if z < -0.14 else -0.0287)
    return finish(b, 0.845, 0.046, (-0.029, 0.06, 0.1))


# -------------------------------------------------------------------- knife

def knife(name):
    b = Builder(name, POLY)
    b.prism("metal", [(0.0, 0.020), (0.15, 0.021), (0.225, -0.001), (0.15, -0.020), (0.0, -0.019)], -0.0022, 0.0022)
    b.box("accent", 0.02, 0.15, 0.003, 0.0075, 0.0026)
    b.box("metal", -0.004, 0.009, -0.029, 0.033, 0.0115)
    b.prism("body", [(-0.118, -0.019), (-0.118, 0.021), (-0.004, 0.022), (-0.004, -0.021)], -0.0125, 0.0125)
    b.box("accent", -0.128, -0.118, -0.023, 0.025, 0.0135)
    b.box("accent", -0.09, -0.07, -0.021, -0.017, 0.0135)
    if b.hi:
        for k in range(7):  # saw back
            z = 0.018 + k * 0.011
            b.prism("metal", [(z, 0.019), (z + 0.011, 0.019), (z + 0.002, 0.027)], -0.0016, 0.0016)
        for k in range(5):  # grip rings
            z = -0.108 + k * 0.021
            b.box("dark", z, z + 0.006, -0.022, 0.0245, 0.0133)
        b.cyl("metal", "x", (0, 0.001, -0.114), 0.029, 0.0055, segs=10)
        b.cyl("dark", "x", (0, 0.001, -0.114), 0.030, 0.0028, segs=8)
    return b


# ---------------------------------------------------------------- grenades

def _lever(b, x, y0, y1, zh=0.008):
    b.box("metal", -zh, zh, y0, y1, 0.0018, xc=x)


def grenade_frag(name):
    b = Builder(name, OLIVE)
    prof = [(0, -0.046), (0.022, -0.044), (0.036, -0.026), (0.041, 0.0), (0.037, 0.026), (0.028, 0.040), (0.0, 0.044)]
    b.lathe("body", prof, (0, 0, 0), "y", segs=16, smooth=True)
    for k in (-0.02, 0.0, 0.02):
        b.cyl("body", "y", (0, k, 0), 0.0035, 0.0415, segs=16)
    b.cyl("metal", "y", (0, 0.055, 0), 0.026, 0.0115, segs=12)
    b.cyl("accent", "y", (0, 0.047, 0), 0.008, 0.0128, segs=12)
    _lever(b, 0.0305, -0.002, 0.060)
    b.cyl("accent", "x", (0.0, 0.066, 0.0), 0.004, 0.011, segs=10)
    return b


def grenade_flash(name):
    b = Builder(name, POLY)
    b.cyl("metal", "y", (0, 0, 0), 0.115, 0.0255, segs=16)
    b.cyl("accent", "y", (0, 0.062, 0), 0.016, 0.0268, segs=16)
    b.cyl("accent", "y", (0, -0.062, 0), 0.016, 0.0268, segs=16)
    b.cyl("body", "y", (0, 0.0, 0), 0.020, 0.0272, segs=16)
    b.cyl("metal", "y", (0, 0.078, 0), 0.020, 0.0115, segs=12)
    _lever(b, 0.0275, -0.01, 0.068)
    return b


def grenade_smoke(name):
    b = Builder(name, OLIVE)
    b.cyl("body", "y", (0, 0, 0), 0.140, 0.0295, segs=16)
    b.cyl("accent", "y", (0, 0.072, 0), 0.014, 0.0305, segs=16)
    b.cyl("accent", "y", (0, 0.030, 0), 0.012, 0.0305, segs=16)
    b.cyl("metal", "y", (0, 0.090, 0), 0.022, 0.0120, segs=12)
    for k in range(6):
        import math
        a = 2 * math.pi * k / 6
        b.box("metal", -0.003 + 0.031 * math.sin(a), 0.003 + 0.031 * math.sin(a), 0.058, 0.068, 0.003, xc=0.031 * math.cos(a))
    _lever(b, 0.0315, -0.02, 0.082)
    return b


def grenade_incendiary(name):
    b = Builder(name, POLY)
    prof = [(0, -0.070), (0.027, -0.070), (0.031, -0.052), (0.032, 0.020), (0.021, 0.048), (0.0115, 0.062), (0.0115, 0.082), (0, 0.082)]
    b.lathe("metal", prof, (0, 0, 0), "y", segs=16, smooth=True)
    b.cyl("accent", "y", (0, -0.010, 0), 0.024, 0.0325, segs=16)
    b.cyl("body", "y", (0, 0.086, 0), 0.016, 0.0135, segs=12)
    _lever(b, 0.0125, 0.060, 0.092, 0.006)
    return b


def grenade_decoy(name):
    b = Builder(name, OLIVE)
    prof = [(0, -0.040), (0.024, -0.040), (0.024, 0.018), (0.018, 0.038), (0, 0.046)]
    b.lathe("body", prof, (0, 0, 0), "y", segs=14)
    b.cyl("accent", "y", (0, -0.012, 0), 0.012, 0.0250, segs=14)
    b.cyl("metal", "y", (0, 0.054, 0), 0.022, 0.0100, segs=12)
    _lever(b, 0.0265, -0.005, 0.056, 0.007)
    return b


# ---------------------------------------------------------------- registry
# id -> (class, builder). Ids must match src/content/Content.cpp.

WEAPONS = {
    "combat_knife": ("knife", lambda n: knife(n)),
    "sentinel_9": ("pistol", lambda n: pistol(n, 0.150, 0.032, 0.026, 0.004)),
    "marshal_45": ("pistol", lambda n: pistol(n, 0.200, 0.034, 0.030, 0.006, hammer=True, grip_w=0.036)),
    "falcon_hp": ("pistol", lambda n: pistol(n, 0.190, 0.036, 0.030, 0.005, grip_w=0.040)),
    "hammer_50": ("pistol", lambda n: pistol(n, 0.255, 0.042, 0.034, 0.020, heavy=True, grip_w=0.040)),
    "viper_m": ("pistol", lambda n: pistol(n, 0.165, 0.032, 0.028, 0.004, mag_ext=0.075, comp=True)),
    "wasp_9": ("smg", smg_wasp),
    "hornet": ("smg", smg_hornet),
    "badger_45": ("smg", smg_badger),
    "lynx_pdw": ("smg", smg_lynx),
    "mantis": ("smg", smg_mantis),
    "kodiak_7": ("rifle", lambda n: ak(n, wood=True)),
    "eagle_4": ("rifle", lambda n: m4(n)),
    "eagle_4s": ("rifle", lambda n: m4(n, supp=True, optic="reddot", barrel_end=0.70)),
    "aegis": ("rifle", bullpup),
    "nomad": ("rifle", lambda n: m4(n, hg_len=0.18, barrel_end=0.56, stock_len=0.20, mag_len=0.10)),
    "tundra_5": ("rifle", lambda n: ak(n, wood=False, brake=0.07, barrel_end=0.82)),
    "longbow": ("sniper", longbow),
    "marksman_sd": ("sniper", marksman),
    "osprey": ("sniper", osprey),
    "breaker_pump": ("shotgun", shotgun_pump),
    "breaker_auto": ("shotgun", shotgun_auto),
    "thumper": ("shotgun", shotgun_double),
    "anvil": ("machinegun", lmg),
    "frag": ("grenade", grenade_frag),
    "flash": ("grenade", grenade_flash),
    "smoke": ("grenade", grenade_smoke),
    "incendiary": ("grenade", grenade_incendiary),
    "decoy": ("grenade", grenade_decoy),
}


# ------------------------------------------------------------------ colour schemes
# id -> (metal, body/furniture, accent), sRGB. Real guns come in black, tan, olive, wood, nickel...
PALETTES = {
    "combat_knife": ((0.70, 0.72, 0.74), (0.07, 0.07, 0.08), (0.28, 0.33, 0.18)),
    "sentinel_9":   ((0.20, 0.21, 0.23), (0.06, 0.06, 0.07), (0.60, 0.55, 0.42)),
    "marshal_45":   ((0.60, 0.61, 0.63), (0.30, 0.17, 0.08), (0.72, 0.58, 0.22)),
    "falcon_hp":    ((0.16, 0.16, 0.18), (0.55, 0.45, 0.30), (0.10, 0.10, 0.10)),
    "hammer_50":    ((0.66, 0.67, 0.69), (0.08, 0.08, 0.09), (0.55, 0.12, 0.10)),
    "viper_m":      ((0.14, 0.14, 0.16), (0.20, 0.26, 0.15), (0.65, 0.15, 0.10)),
    "wasp_9":       ((0.18, 0.19, 0.21), (0.07, 0.07, 0.08), (0.80, 0.40, 0.10)),
    "hornet":       ((0.15, 0.15, 0.17), (0.56, 0.46, 0.31), (0.12, 0.12, 0.12)),
    "badger_45":    ((0.17, 0.18, 0.19), (0.21, 0.27, 0.16), (0.60, 0.55, 0.40)),
    "lynx_pdw":     ((0.30, 0.31, 0.33), (0.13, 0.15, 0.16), (0.30, 0.55, 0.25)),
    "mantis":       ((0.12, 0.12, 0.13), (0.50, 0.42, 0.30), (0.75, 0.30, 0.10)),
    "kodiak_7":     ((0.16, 0.16, 0.17), (0.34, 0.20, 0.09), (0.45, 0.45, 0.46)),
    "eagle_4":      ((0.22, 0.23, 0.25), (0.06, 0.06, 0.07), (0.60, 0.60, 0.62)),
    "eagle_4s":     ((0.14, 0.14, 0.15), (0.56, 0.46, 0.31), (0.55, 0.12, 0.10)),
    "aegis":        ((0.20, 0.21, 0.22), (0.22, 0.28, 0.17), (0.70, 0.62, 0.20)),
    "nomad":        ((0.18, 0.19, 0.20), (0.40, 0.37, 0.30), (0.25, 0.25, 0.26)),
    "tundra_5":     ((0.17, 0.17, 0.18), (0.18, 0.25, 0.14), (0.60, 0.35, 0.10)),
    "longbow":      ((0.13, 0.14, 0.15), (0.40, 0.25, 0.12), (0.30, 0.30, 0.31)),
    "marksman_sd":  ((0.12, 0.12, 0.13), (0.07, 0.07, 0.08), (0.50, 0.50, 0.52)),
    "osprey":       ((0.15, 0.16, 0.15), (0.17, 0.23, 0.13), (0.55, 0.50, 0.30)),
    "breaker_pump": ((0.14, 0.15, 0.17), (0.30, 0.17, 0.08), (0.56, 0.09, 0.07)),
    "breaker_auto": ((0.20, 0.21, 0.22), (0.07, 0.07, 0.08), (0.75, 0.30, 0.10)),
    "thumper":      ((0.62, 0.63, 0.65), (0.38, 0.23, 0.11), (0.72, 0.58, 0.22)),
    "anvil":        ((0.13, 0.14, 0.14), (0.20, 0.25, 0.15), (0.70, 0.35, 0.10)),
    "frag":         ((0.30, 0.31, 0.30), (0.22, 0.28, 0.16), (0.75, 0.70, 0.30)),
    "flash":        ((0.65, 0.66, 0.68), (0.22, 0.24, 0.28), (0.85, 0.85, 0.30)),
    "smoke":        ((0.55, 0.56, 0.58), (0.50, 0.55, 0.58), (0.30, 0.40, 0.55)),
    "incendiary":   ((0.35, 0.35, 0.36), (0.50, 0.14, 0.08), (0.90, 0.60, 0.15)),
    "decoy":        ((0.35, 0.35, 0.34), (0.62, 0.52, 0.30), (0.20, 0.20, 0.20)),
}


def apply_palette(b, wid):
    pal = PALETTES.get(wid)
    if pal:
        for mat, col in zip(("metal", "body", "accent"), pal):
            b.materials[mat]["color"] = tuple(col) + (1.0,)


def catalogue_ids():
    """Weapon ids from the C++ catalogue, so the models can never drift out of sync with it."""
    here = os.path.dirname(os.path.abspath(__file__))
    src = open(os.path.join(here, "..", "src", "content", "Content.cpp"), encoding="utf-8").read()
    block = src.split("const WeaponDef kWeapons[]")[1].split("};")[0]
    return re.findall(r'\{"([a-z0-9_]+)",\s*"', block)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..", "assets", "models", "weapons")
    os.makedirs(out_dir, exist_ok=True)
    runtime_dir = os.path.join(here, "..", "assets", "runtime", "weapons")  # packed into the APK
    os.makedirs(runtime_dir, exist_ok=True)

    ids = catalogue_ids()
    missing = [i for i in ids if i not in WEAPONS]
    extra = [i for i in WEAPONS if i not in ids]
    assert not missing and not extra, f"catalogue mismatch: missing models {missing}, unknown models {extra}"

    total_tris = 0
    print(f"{'weapon':<14}{'class':<11}{'tris':>6}{'length m':>10}{'size KB':>9}")
    for wid in ids:
        cls, build = WEAPONS[wid]
        b = build(wid)
        apply_palette(b, wid)
        path = os.path.join(out_dir, f"{wid}.glb")
        size = export_glb(path, b, extras={"class": cls, "weapon_id": wid})
        export_wmesh(os.path.join(runtime_dir, f"{wid}.wmesh"), b)
        Builder.default_hi = False  # plain version for the guns other characters carry
        low = build(wid)
        apply_palette(low, wid)
        export_wmesh(os.path.join(runtime_dir, f"{wid}_lo.wmesh"), low)
        Builder.default_hi = True
        info = validate_glb(path)
        length = float(info["max"][2] - info["min"][2]) if cls not in ("grenade",) else float(info["max"][1] - info["min"][1])
        total_tris += info["triangles"]
        print(f"{wid:<14}{cls:<11}{info['triangles']:>6}{length:>10.3f}{size / 1024:>9.1f}")
    print(f"{len(ids)} models, {total_tris} triangles total -> {os.path.abspath(out_dir)}")


if __name__ == "__main__":
    main()
