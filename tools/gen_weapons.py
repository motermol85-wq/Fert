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


def grip(b, zt, yt, drop, depth, slant, xh, mat="body"):
    """Pistol grip: top edge at height yt, leaning backwards by `slant`."""
    b.prism(mat, [(zt, yt), (zt - depth, yt), (zt - depth - slant, yt - drop), (zt - slant, yt - drop)], -xh, xh)


def trigger_group(b, z, ytop, length=0.05, drop=0.048):
    b.box("metal", z + length - 0.005, z + length, ytop - drop, ytop, 0.0055)
    b.box("metal", z, z + length, ytop - drop, ytop - drop + 0.005, 0.0055)
    b.box("metal", z + 0.012, z + 0.018, ytop - 0.034, ytop, 0.003)


def rail(b, z0, z1, y, xh=0.0105):
    b.box("metal", z0, z1, y, y + 0.004, xh)
    z = z0 + 0.004
    while z + 0.007 < z1:
        b.box("metal", z, z + 0.007, y + 0.004, y + 0.0085, xh)
        z += 0.0135


def scope(b, zc, y, length=0.30, r=0.0155, bell=0.0265):
    h = length / 2
    prof = [(0, -h), (0.022, -h), (0.022, -h + 0.04), (r, -h + 0.06), (r, h - 0.07), (bell, h - 0.04), (bell, h), (0, h)]
    b.lathe("body", prof, (0, y, zc), "z", segs=14)
    b.box("accent", zc - 0.012, zc + 0.012, y + r - 0.002, y + r + 0.012, 0.009)          # elevation turret
    b.box("accent", zc - 0.012, zc + 0.012, y - 0.009, y + 0.009, 0.0155 + 0.011)          # windage turret
    for dz in (-0.07, 0.07):
        b.box("metal", zc + dz - 0.012, zc + dz + 0.012, y - 0.032, y - 0.005, 0.0125)     # rings
    b.box("accent", zc + h - 0.004, zc + h, y - 0.019, y + 0.019, 0.019)                   # lens cap


def magwell_mag(b, pts, thick, xh, mat="metal"):
    with moving(b, MAG):
        b.strip(mat, pts, thick, xh)
        zb, yb = pts[-1]
        b.box("accent", zb - thick / 2 - 0.004, zb + thick / 2 + 0.004, yb - 0.008, yb, xh + 0.002)
        for k in (-1, 1):  # pressed ribs down the sides
            b.strip("accent", [(z + k * thick * 0.22, y) for z, y in pts], 0.0022, xh + 0.0006)


def suppressor(b, z0, y, length=0.20, r=0.022):
    b.cyl("body", "z", (0, y, z0 + length / 2), length, r, segs=14)
    for k in range(3):
        b.cyl("accent", "z", (0, y, z0 + 0.03 + k * 0.07), 0.008, r + 0.002, segs=14)


def finish(b, muzzle_z, muzzle_y, eject=None):
    b.socket("muzzle", (0, muzzle_y, muzzle_z))
    b.socket("ejector", eject if eject else (-0.018, muzzle_y + 0.02, 0.02))
    return b


def serrations(b, z0, z1, y0, y1, xh, n=7, mat="accent"):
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
        b.box("accent", z, z + step * 0.55, y0, y1, xh + 0.0014)


def ejection_port(b, z0, z1, y0, y1, xh):
    """Ejection port on the left side (-X) with a dust cover edge."""
    b.box("accent", z0, z1, y0, y1, 0.0012, xc=-xh - 0.0010)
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


# ------------------------------------------------------------------- pistols

def pistol(name, slide_len, slide_h, slide_w, barrel_out=0.004, mag_ext=0.0, hammer=False, comp=False,
           heavy=False, grip_w=0.034):
    b = Builder(name, POLY)
    top = 0.048
    zr, zf = -0.062, -0.062 + slide_len
    bottom = top - slide_h
    xh = slide_w / 2
    with moving(b, SLIDE):
        b.prism("metal", [(zr, bottom), (zf, bottom), (zf, top - 0.007), (zf - 0.012, top), (zr, top)], -xh, xh)
    b.box("body", zr + 0.004, zf - 0.015 - (0.02 if heavy else 0.0), bottom - 0.024, bottom + 0.003, xh - 0.002)  # frame
    if heavy:
        b.box("metal", zf - 0.04, zf - 0.005, bottom - 0.02, bottom, xh - 0.004)                                    # barrel lug
    grip(b, 0.004, bottom + 0.003, 0.112 - (bottom - 0.014) * 0 + 0.0, 0.054, 0.024, grip_w / 2)
    gb = bottom + 0.003 - 0.112
    with moving(b, MAG):
        b.box("accent", -0.088, -0.020, gb - 0.006 - mag_ext, gb, grip_w / 2 + 0.002)                                   # magazine floor plate
    with moving(b, MAG):  # the magazine body hides inside the grip until it is pulled out
        b.strip("metal", [(-0.022, bottom - 0.008), (-0.047, gb)], 0.030, grip_w / 2 - 0.004)
    if mag_ext:
        b.part = MAG
        b.box("metal", -0.080, -0.026, gb - mag_ext, gb + 0.002, grip_w / 2 - 0.003)
        b.part = 0
    trigger_group(b, 0.002, bottom + 0.003, length=0.040, drop=0.046)
    b.cyl("metal", "z", (0, top - 0.016, zf + barrel_out / 2 - 0.004), barrel_out + 0.016, 0.0058, segs=10)
    with moving(b, SLIDE):
        b.box("accent", zr + 0.004, zr + 0.014, top, top + 0.007, 0.007)                                                 # rear sight
    with moving(b, SLIDE):
        b.box("accent", zf - 0.025, zf - 0.015, top, top + 0.006, 0.0025)                                                # front sight
    with moving(b, SLIDE):
        serrations(b, zr + 0.006, zr + 0.050, bottom + 0.004, top - 0.004, xh, n=6, mat="metal")                           # rear cocking grooves
    with moving(b, SLIDE):
        ejection_port(b, zr + 0.060, zr + 0.060 + min(0.05, slide_len * 0.28), top - 0.020, top - 0.004, xh)
    with moving(b, SLIDE):
        b.box("accent", zr + 0.004, zf - 0.012, top - 0.0035, top, 0.0045)                                              # slide top rib
    b.box("metal", zf - 0.032, zf - 0.006, bottom - 0.004, bottom + 0.006, xh - 0.003)                                # recoil spring guide
    b.box("metal", 0.018, 0.040, bottom - 0.020, bottom - 0.008, 0.0045)                                              # slide stop
    b.cyl("metal", "x", (0, bottom + 0.012, zr + 0.082), xh * 2 + 0.002, 0.0028, segs=8)                              # takedown pin
    for k in range(5):                                                                                                  # grip texture bands
        y = bottom - 0.014 - k * 0.018
        sl = 0.024 * (bottom + 0.003 - y) / 0.112
        b.box("accent", -0.050 - sl + 0.004, 0.004 - sl - 0.004, y - 0.0035, y, grip_w / 2 + 0.0008)
    if hammer:
        b.box("metal", zr - 0.012, zr + 0.003, top - 0.014, top + 0.004, 0.004)
    if comp:
        b.box("accent", zf - 0.045, zf, top, top + 0.008, 0.009)
    return finish(b, zf + barrel_out, top - 0.016, (-xh - 0.002, top - 0.006, zr + 0.07))


# ---------------------------------------------------------------------- AK type

def ak(name, wood=True, barrel_end=0.80, brake=0.06, hg_len=0.26):
    b = Builder(name, WOOD if wood else POLY)
    b.prism("metal", [(-0.12, -0.012), (0.22, -0.012), (0.22, 0.062), (0.0, 0.074), (-0.12, 0.062)], -0.017, 0.017)
    b.prism("body", [(-0.12, 0.055), (-0.37, 0.046), (-0.37, -0.075), (-0.12, -0.026)], -0.02, 0.02)
    b.box("accent", -0.376, -0.37, -0.078, 0.049, 0.0215)
    grip(b, 0.012, -0.012, 0.100, 0.042, 0.018, 0.0155)
    trigger_group(b, 0.026, -0.012)
    magwell_mag(b, [(0.112, -0.008), (0.122, -0.07), (0.142, -0.13), (0.172, -0.188)], 0.032, 0.0155)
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
    b.prism("metal", [(-0.12, 0.062), (0.0, 0.074), (0.22, 0.062), (0.22, 0.067), (0.0, 0.080), (-0.12, 0.067)], -0.014, 0.014)  # dust cover ridge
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
    b.prism("body", [(-0.15, 0.056), (-0.15 - stock_len * 0.62, 0.044), (-0.15 - stock_len * 0.62, -0.05), (-0.15, -0.012)], -0.0185, 0.0185)
    b.box("accent", -0.152 - stock_len * 0.62, -0.146 - stock_len * 0.62, -0.052, 0.046, 0.02)
    b.cyl("body", "z", (0, 0.040, 0.22 + hg_len / 2), hg_len, 0.0255, segs=12)
    b.cyl("metal", "z", (0, 0.040, (0.20 + barrel_end) / 2), barrel_end - 0.20, 0.0085, segs=12)
    b.box("metal", barrel_end - 0.22, barrel_end - 0.20, 0.032, 0.100, 0.0085)
    b.box("accent", barrel_end - 0.214, barrel_end - 0.208, 0.100, 0.112, 0.0022)
    mend = barrel_end
    if supp:
        suppressor(b, barrel_end - 0.01, 0.040, length=0.21, r=0.0215)
        mend = barrel_end + 0.20
    else:
        b.cyl("accent", "z", (0, 0.040, barrel_end + 0.025), 0.06, 0.0115, segs=12)
        mend = barrel_end + 0.055
    b.box("metal", -0.045, -0.025, 0.082, 0.104, 0.007)
    if optic == "reddot":
        b.prism("body", [(-0.01, 0.082), (0.075, 0.082), (0.075, 0.128), (-0.01, 0.128)], -0.0175, 0.0175)
        b.box("accent", 0.066, 0.075, 0.098, 0.124, 0.0135)
    if scope_zoom:
        scope(b, 0.08, 0.106, length=0.32)
    with moving(b, SLIDE):
        b.box("metal", 0.04, 0.07, 0.044, 0.054, 0.0055, xc=-0.024)
    ejection_port(b, -0.005, 0.075, 0.040, 0.066, 0.0165)                                                          # port with dust cover
    b.box("metal", -0.10, -0.098, 0.032, 0.078, 0.0172)                                                            # upper/lower split line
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
    b.box("accent", -0.306, -0.30, -0.042, 0.062, 0.0265)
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
    return finish(b, 0.675, 0.040, (-0.027, 0.060, 0.08))


# -------------------------------------------------------------------- SMGs

def smg_hornet(name):
    b = Builder(name, POLY)
    b.prism("metal", [(-0.15, -0.006), (0.19, -0.006), (0.19, 0.062), (-0.15, 0.062)], -0.021, 0.021)
    b.prism("body", [(-0.15, 0.052), (-0.34, 0.042), (-0.34, -0.062), (-0.15, -0.012)], -0.02, 0.02)
    b.box("accent", -0.346, -0.34, -0.064, 0.044, 0.021)
    grip(b, 0.018, -0.006, 0.098, 0.040, 0.018, 0.0165)
    trigger_group(b, 0.030, -0.006)
    magwell_mag(b, [(0.078, -0.004), (0.082, -0.075), (0.098, -0.138), (0.124, -0.185)], 0.027, 0.0125)
    b.prism("body", [(0.10, -0.024), (0.27, -0.020), (0.27, 0.040), (0.10, 0.044)], -0.0255, 0.0255)
    b.cyl("metal", "z", (0, 0.034, 0.30), 0.22, 0.0125, segs=12)
    b.cyl("accent", "z", (0, 0.034, 0.415), 0.02, 0.0145, segs=12)
    b.box("accent", 0.385, 0.395, 0.044, 0.062, 0.003)
    b.cyl("accent", "z", (0, 0.070, -0.12), 0.025, 0.014, segs=10)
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
    b.box("accent", -0.322, -0.314, 0.0, 0.088, 0.021)
    b.box("accent", 0.255, 0.265, 0.066, 0.082, 0.003)
    b.box("accent", -0.054, -0.044, 0.066, 0.078, 0.008)
    return finish(b, 0.325, 0.034, (-0.022, 0.05, 0.02))


def smg_badger(name):
    b = Builder(name, POLY)
    b.prism("body", [(-0.20, 0.060), (-0.20, -0.028), (0.02, -0.030), (0.22, -0.020), (0.22, 0.072), (-0.04, 0.078)], -0.0245, 0.0245)
    rail(b, -0.06, 0.22, 0.078, 0.0095)
    b.prism("body", [(-0.20, 0.052), (-0.20 - 0.14, 0.042), (-0.34, -0.060), (-0.20, -0.028)], -0.019, 0.019)
    b.box("accent", -0.346, -0.34, -0.062, 0.044, 0.02)
    grip(b, 0.010, -0.028, 0.098, 0.040, 0.020, 0.0165)
    trigger_group(b, 0.030, -0.028)
    magwell_mag(b, [(0.070, -0.026), (0.074, -0.18)], 0.034, 0.0145, "body")
    b.cyl("metal", "z", (0, 0.036, 0.31), 0.18, 0.0105, segs=12)
    b.cyl("accent", "z", (0, 0.036, 0.405), 0.018, 0.0125, segs=12)
    b.box("accent", 0.10, 0.108, 0.078, 0.090, 0.006)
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
    b.box("accent", -0.306, -0.298, -0.03, 0.060, 0.0285)
    grip(b, 0.015, -0.008, 0.095, 0.040, 0.018, 0.0155)
    trigger_group(b, 0.030, -0.008)
    b.box("body", 0.19, 0.225, -0.095, -0.020, 0.0125)
    magwell_mag(b, [(0.068, -0.006), (0.072, -0.09), (0.082, -0.155)], 0.028, 0.0125)
    b.cyl("metal", "z", (0, 0.036, 0.34), 0.20, 0.0095, segs=10)
    suppressor(b, 0.34, 0.036, length=0.17, r=0.0195)
    return finish(b, 0.51, 0.036, (-0.021, 0.056, 0.02))


# ----------------------------------------------------------------- snipers

def longbow(name):
    b = Builder(name, WOOD)
    b.prism("body", [(-0.38, 0.034), (-0.38, -0.075), (-0.12, -0.048), (-0.05, -0.02), (-0.05, 0.045), (-0.14, 0.050)], -0.021, 0.021)
    b.prism("body", [(-0.06, 0.0), (0.06, 0.0), (0.08, -0.045), (0.0, -0.10), (-0.06, -0.10)], -0.019, 0.019)
    b.prism("body", [(-0.06, -0.03), (0.52, -0.03), (0.52, 0.028), (-0.06, 0.028)], -0.0195, 0.0195)
    b.box("accent", -0.386, -0.38, -0.077, 0.036, 0.0225)
    b.box("metal", -0.05, 0.22, 0.020, 0.060, 0.0165)
    b.cyl("metal", "z", (0, 0.040, 0.59), 0.74, 0.0108, 0.0085, segs=12)
    b.cyl("accent", "z", (0, 0.040, 0.975), 0.05, 0.0105, segs=10)
    with moving(b, SLIDE):
        b.cyl("metal", "x", (-0.040, 0.045, -0.002), 0.050, 0.0042, segs=8)
    with moving(b, SLIDE):
        b.cyl("accent", "x", (-0.068, 0.045, -0.002), 0.014, 0.0095, segs=10)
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
    b.box("accent", -0.428, -0.42, -0.087, 0.042, 0.0265)
    b.prism("metal", [(-0.04, -0.01), (0.34, -0.01), (0.34, 0.072), (-0.04, 0.072)], -0.021, 0.021)
    rail(b, -0.02, 0.34, 0.072, 0.012)
    grip(b, 0.02, -0.010, 0.100, 0.042, 0.016, 0.0165)
    trigger_group(b, 0.040, -0.010, length=0.05)
    with moving(b, MAG):
        b.box("accent", 0.09, 0.19, -0.10, -0.010, 0.0225)
    b.cyl("metal", "z", (0, 0.045, 0.68), 0.70, 0.0165, 0.0135, segs=14)
    b.cyl("accent", "z", (0, 0.045, 1.075), 0.11, 0.0235, segs=14)
    b.box("accent", 1.03, 1.12, 0.042, 0.050, 0.030)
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
    b.box("accent", -0.406, -0.40, -0.077, 0.042, 0.0225)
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
    b.cyl("accent", "z", (0, 0.046, 0.835), 0.04, 0.0140, segs=12)
    with moving(b, SLIDE):
        b.box("metal", 0.01, 0.04, 0.045, 0.055, 0.0055, xc=-0.021)
    return finish(b, 0.855, 0.046, (-0.022, 0.044, 0.05))


def shotgun_auto(name):
    b = Builder(name, POLY)
    b.prism("body", [(-0.38, 0.044), (-0.38, -0.070), (-0.10, -0.042), (-0.04, -0.02), (-0.04, 0.052), (-0.14, 0.056)], -0.02, 0.02)
    b.box("accent", -0.386, -0.38, -0.072, 0.046, 0.0215)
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
    with moving(b, SLIDE):
        b.box("metal", 0.05, 0.085, 0.048, 0.058, 0.0055, xc=-0.024)
    return finish(b, 0.795, 0.046, (-0.023, 0.055, 0.1))


def shotgun_double(name):
    b = Builder(name, WOOD)
    b.prism("body", [(-0.30, 0.040), (-0.30, -0.070), (-0.09, -0.042), (-0.03, -0.018), (-0.03, 0.050), (-0.12, 0.054)], -0.021, 0.021)
    b.box("accent", -0.306, -0.30, -0.072, 0.042, 0.0225)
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
    return finish(b, 0.51, 0.040, (-0.021, 0.05, 0.05))


# --------------------------------------------------------------------- LMG

def lmg(name):
    b = Builder(name, POLY)
    b.prism("metal", [(-0.14, -0.024), (0.32, -0.024), (0.32, 0.084), (-0.14, 0.084)], -0.0285, 0.0285)
    b.box("metal", 0.0, 0.26, 0.084, 0.100, 0.0245)
    b.prism("body", [(-0.14, 0.060), (-0.40, 0.050), (-0.40, -0.082), (-0.14, -0.030)], -0.0215, 0.0215)
    b.box("accent", -0.406, -0.40, -0.084, 0.052, 0.0225)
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
    "breaker_pump": ((0.14, 0.15, 0.17), (0.30, 0.17, 0.08), (0.55, 0.55, 0.56)),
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
        info = validate_glb(path)
        length = float(info["max"][2] - info["min"][2]) if cls not in ("grenade",) else float(info["max"][1] - info["min"][1])
        total_tris += info["triangles"]
        print(f"{wid:<14}{cls:<11}{info['triangles']:>6}{length:>10.3f}{size / 1024:>9.1f}")
    print(f"{len(ids)} models, {total_tris} triangles total -> {os.path.abspath(out_dir)}")


if __name__ == "__main__":
    main()
