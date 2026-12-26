#!/usr/bin/env python3
"""Builds assets/runtime/sounds/*.pcm (mono, 48 kHz, int16) from public-domain (CC0) recordings.

usage: gen_sounds.py <firearm "Prepared SFX" dir> <firearm "Master Tracks" dir> <kenney impact dir>
                     <kenney rpg audio dir> <Fantozzi footsteps ogg dir>

Sources:
  The Free Firearm Sound Library (Still North Media / Ben Jaszczak), CC0
  Kenney "Impact Sounds" and "RPG Audio" (kenney.nl), CC0
  Fantozzi's Footsteps (OpenGameArt), CC0
Voice recordings already in the folder are left as they are.
"""
import os
import subprocess
import sys

import numpy as np

RATE = 48000
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "runtime", "sounds")


def load(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-i", path, "-ac", "1", "-ar", str(RATE), "-f", "f32le", "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, dtype=np.float32).astype(np.float64)


def trim(x, level=0.02):
    """Drops the silence in front."""
    loud = np.flatnonzero(np.abs(x) > level * np.max(np.abs(x)))
    return x[max(0, loud[0] - int(0.001 * RATE)):] if len(loud) else x


def fade(x, seconds):
    n = min(len(x), int(seconds * RATE))
    y = x.copy()
    if n:
        y[-n:] *= np.linspace(1.0, 0.0, n) ** 1.6
    return y


def cut(x, seconds, tail=None):
    y = x[: int(seconds * RATE)]
    return fade(y, tail if tail is not None else seconds * 0.35)


def pitch(x, factor):
    """factor < 1: lower and longer."""
    n = int(len(x) / factor)
    return np.interp(np.arange(n) * factor, np.arange(len(x)), x)


def lowpass(x, hz):
    spec = np.fft.rfft(x, n=len(x) * 2)
    f = np.fft.rfftfreq(len(x) * 2, 1.0 / RATE)
    spec *= 1.0 / (1.0 + (f / hz) ** 4)
    return np.fft.irfft(spec)[: len(x)]


def norm(x):
    return x / (np.max(np.abs(x)) + 1e-9)


def mix(*layers):
    """layers of (signal, delay in seconds, gain); every signal is peak normalised first."""
    n = max(int(d * RATE) + len(s) for s, d, _ in layers)
    out = np.zeros(n)
    for s, d, g in layers:
        i = int(d * RATE)
        out[i:i + len(s)] += norm(s) * g
    return out


def punchy(x, drive):
    """Soft saturation: raw gunshot recordings are all peak and sound faint on a phone speaker."""
    return np.tanh(norm(x) * drive) / np.tanh(drive)


def follow(x, release=0.07):
    """Peak envelope: instant attack, exponential release."""
    k = np.exp(-1.0 / (release * RATE))
    env = np.empty(len(x))
    level = 0.0
    for i, v in enumerate(np.abs(x).tolist()):
        level = v if v > level else level * k
        env[i] = level
    return env


def squash(x, amount):
    """Upward compression: brings the body and the tail of a shot up towards its crack."""
    x = norm(x)
    return norm(x * (follow(x) + 0.015) ** (-amount))


def hall(x, seconds):
    """The yard answering back: a decaying noise tail plus two slaps off the walls."""
    n = int(seconds * RATE)
    ir = np.random.default_rng(7).standard_normal(n) * np.exp(-6.9 * np.arange(n) / n)
    ir = lowpass(ir, 2600.0)
    ir[: int(0.014 * RATE)] = 0.0
    size = len(x) + n
    wet = np.fft.irfft(np.fft.rfft(x, size) * np.fft.rfft(ir, size), size)
    return wet


def bang(x, seconds, rate=1.0, tail=1.2, wet=0.46, weight=0.9):
    """An unsuppressed gunshot for a phone speaker: hard crack, a chest thump that lasts long
    enough to be heard as loud, and a ringing tail. The raw recordings are one 20 ms spike,
    which plays back sounding like a suppressor."""
    x = pitch(x, rate)
    crack = squash(np.tanh(norm(x) * 5.0), 0.42)
    low = squash(lowpass(pitch(x, 0.60), 1200.0), 0.60)
    t = np.arange(len(low)) / RATE
    low *= np.where(t < 0.14, 1.0, np.exp(-(t - 0.14) / 0.17))
    mid = squash(lowpass(pitch(x, 0.82), 3200.0), 0.55)
    shot = mix((crack, 0.0, 1.0), (low, 0.001, weight), (mid, 0.006, 0.45))
    slap = lowpass(shot, 2000.0)
    shot = mix((shot, 0.0, 1.0), (hall(shot, tail), 0.0, wet), (slap, 0.105, 0.20), (slap, 0.235, 0.11))
    shot = shot[: int(seconds * RATE)]
    t = np.arange(len(shot)) / RATE
    shot = squash(shot, 0.22) * np.where(t < 0.18, 1.0, np.exp(-(t - 0.18) / (seconds * 0.26)))
    return fade(np.tanh(norm(shot) * 3.8) / np.tanh(3.8), seconds * 0.4)


def shots(path, count, seconds):
    """Cuts single shots out of a take."""
    x = load(path)
    peak = np.max(np.abs(x))
    hop = int(0.002 * RATE)
    env = np.abs(x[: len(x) // hop * hop]).reshape(-1, hop).max(axis=1)
    onsets = []
    quiet = int(0.25 / 0.002)
    for i in range(1, len(env)):
        if env[i] > 0.30 * peak and (i < quiet or np.max(env[i - quiet:i - 2]) < 0.22 * peak):
            if not onsets or (i - onsets[-1]) * 0.002 > 0.4:
                onsets.append(i)
    out = []
    for k, i in enumerate(onsets):
        a = max(0, i * hop - int(0.004 * RATE))
        b = a + int(seconds * RATE)
        if k + 1 < len(onsets):
            b = min(b, onsets[k + 1] * hop - int(0.03 * RATE))
        seg = trim(x[a:b], 0.05)
        if len(seg) > 0.25 * RATE:
            out.append(fade(seg, len(seg) / RATE * 0.45))
    out.sort(key=len, reverse=True)
    if not out:
        raise SystemExit("no shot found in " + path)
    return out[:count]


def write(name, variants, peak):
    for old in [f for f in os.listdir(OUT) if f == name + ".pcm" or (f.startswith(name + "_") and f[len(name) + 1:-4].isdigit())]:
        os.remove(os.path.join(OUT, old))
    for k, x in enumerate(variants):
        y = norm(x)
        n = min(64, len(y))
        y[-n:] *= np.linspace(1.0, 0.0, n)
        data = (y * peak * 32000.0).astype("<i2")
        with open(os.path.join(OUT, name + ("" if k == 0 else "_%d" % k) + ".pcm"), "wb") as f:
            f.write(data.tobytes())
    print("%-14s %d x %.2fs" % (name, len(variants), len(variants[0]) / RATE))


def main():
    guns, raw, impact, rpg, steps = sys.argv[1:6]

    def gun(rel):
        return os.path.join(guns, rel)

    def hit(name, k):
        return trim(load(os.path.join(impact, "%s_%03d.ogg" % (name, k))), 0.08)

    def foley(name):
        return trim(load(os.path.join(rpg, name + ".ogg")), 0.12)

    def step(name):
        return trim(load(os.path.join(steps, "Fantozzi-%s.ogg" % name)), 0.05)

    # ---- gunshots, one set for each kind of weapon
    def shot_set(name, rel, seconds, peak, **kw):
        write(name, [bang(s, seconds, **kw) for s in shots(gun(rel), 3, 1.6)], peak)

    shot_set("shot_pistol", "Walther PPQ/X_39P.wav", 0.90, 0.94, tail=0.8, weight=0.95)
    shot_set("shot_heavy", "1911/A_42P.wav", 1.20, 1.00, rate=0.84, tail=1.1, weight=1.1)
    shot_set("shot_smg", "Carl Gustav M45/G_31P.wav", 0.75, 0.90, tail=0.7, wet=0.38, weight=0.9)
    shot_set("shot_rifle", "AK-47/C_28P.wav", 1.35, 1.00, tail=1.4, weight=1.1)
    shot_set("shot_carbine", "AR-15/D_32P.wav", 1.20, 0.97, tail=1.2, weight=0.95)
    shot_set("shot_sniper", "Mosin Nagant/M_21P.wav", 2.20, 1.00, rate=0.90, tail=2.2, wet=0.42, weight=1.25)
    shot_set("shot_shotgun", "Nova/O_21P.wav", 1.50, 1.00, rate=0.92, tail=1.5, weight=1.3)
    shot_set("shot_lmg", "SKS/U_14P.wav", 0.95, 0.97, tail=0.9, weight=1.0)
    shot_set("shot_far", "AK-47/C_31P.wav", 1.50, 0.70, tail=1.6, wet=0.55, weight=0.7)
    quiet = []
    for k in range(3):
        s = load(os.path.join(raw, "Marvel Suppressed .22 Handgun", "J_%d.wav" % k))
        i = int(np.argmax(np.abs(s) > 0.4 * np.max(np.abs(s))))
        seg = s[max(0, i - int(0.003 * RATE)): i + int(0.45 * RATE)]
        quiet.append(fade(punchy(lowpass(pitch(seg, 0.78), 5200.0), 2.5), 0.3))
    write("shot_silenced", quiet, 0.70)

    # ---- knife and handling
    write("knife", [cut(foley("knife_slice"), 0.45), cut(foley("knife_slice_2"), 0.45)], 0.55)
    write("draw", [mix((cut(foley("cloth_2"), 0.30), 0.0, 0.5), (cut(foley("metal_click"), 0.25), 0.12, 0.8))], 0.45)
    write("pickup", [mix((cut(foley("cloth_belt"), 0.40), 0.0, 0.6), (foley("belt_handle_1"), 0.10, 0.9),
                         (cut(foley("metal_latch"), 0.2), 0.24, 0.6))], 0.55)
    write("buy", [mix((cut(foley("handle_coins"), 0.6), 0.0, 0.7), (foley("metal_latch"), 0.22, 0.9))], 0.55)
    write("empty", [cut(foley("metal_click"), 0.14)], 0.45)
    # magazine out, magazine in, charging handle
    write("reload", [mix((cut(foley("cloth_1"), 0.45), 0.0, 0.25), (foley("metal_latch"), 0.12, 0.85),
                         (foley("belt_handle_1"), 0.24, 0.55), (cut(foley("handle_small_leather"), 0.3), 0.62, 0.35),
                         (pitch(hit("impact_metal_light", 1), 0.72), 0.98, 0.55), (pitch(foley("metal_latch"), 0.8), 1.03, 1.0),
                         (cut(pitch(foley("belt_handle_2"), 1.15), 0.28), 1.52, 0.6),
                         (pitch(foley("metal_latch"), 0.72), 1.70, 0.9), (pitch(hit("impact_metal_medium", 2), 0.8), 1.86, 0.75))], 0.72)
    write("reload_pistol", [mix((foley("metal_click"), 0.05, 0.8), (cut(foley("handle_small_leather_2"), 0.3), 0.14, 0.4),
                                (pitch(hit("impact_metal_light", 4), 1.1), 0.62, 0.45), (foley("metal_latch"), 0.66, 1.0),
                                (cut(pitch(foley("belt_handle_1"), 1.4), 0.2), 0.98, 0.55),
                                (pitch(foley("metal_latch"), 1.15), 1.16, 0.9), (pitch(hit("impact_metal_medium", 4), 1.25), 1.22, 0.6))], 0.70)

    # ---- bodies
    write("hit", [mix((hit("impact_punch_medium", k), 0.0, 1.0), (pitch(hit("impact_soft_medium", k), 1.2), 0.0, 0.5)) for k in (0, 1, 2)], 0.62)
    write("kill", [mix((hit("impact_punch_heavy", k), 0.0, 1.0), (pitch(hit("impact_soft_heavy", k), 0.8), 0.07, 0.8)) for k in (0, 2)], 0.72)
    write("splat", [mix((pitch(hit("impact_soft_heavy", k), 0.72), 0.0, 1.0), (pitch(hit("impact_punch_medium", k), 0.62), 0.015, 0.55))
                    for k in (1, 3, 4)], 0.58)
    voice = load(os.path.join(OUT, "yelp.pcm")) if False else np.fromfile(os.path.join(OUT, "yelp.pcm"), dtype="<i2").astype(np.float64)
    write("hurt", [mix((hit("impact_punch_heavy", k), 0.0, 1.0), (fade(pitch(trim(voice, 0.08), r)[: int(0.34 * RATE)], 0.12), 0.02, 0.6))
                   for k, r in ((1, 0.82), (3, 0.90))], 0.82)
    write("heart", [mix((lowpass(pitch(hit("impact_soft_heavy", 0), 0.55), 130.0), 0.0, 1.0),
                        (lowpass(pitch(hit("impact_soft_heavy", 1), 0.60), 130.0), 0.23, 0.75))], 0.60)

    # ---- moving about
    write("step", [step(n) for n in ("StoneL1", "StoneR1", "StoneL2", "StoneR2", "StoneL3", "StoneR3")], 0.40)
    write("land", [mix((step("StoneL1"), 0.0, 0.9), (step("StoneR2"), 0.03, 0.9), (pitch(hit("impact_soft_medium", 2), 0.8), 0.0, 0.8),
                       (cut(foley("cloth_3"), 0.35), 0.02, 0.3))], 0.60)

    # ---- explosion: heavy shots slowed right down, falling metal, echoes off the walls
    a = shots(gun("Nova/O_21P.wav"), 1, 1.5)[0]
    b = shots(gun("Mosin Nagant/M_21P.wav"), 1, 2.0)[0]
    blast = mix((punchy(pitch(a, 0.42), 3.5), 0.0, 1.0), (punchy(pitch(b, 0.55), 3.0), 0.015, 0.8),
                (lowpass(pitch(a, 0.24), 160.0), 0.0, 0.9), (pitch(hit("impact_metal_heavy", 1), 0.6), 0.16, 0.20),
                (pitch(hit("impact_plate_medium", 0), 0.8), 0.42, 0.14), (pitch(hit("impact_tin_medium", 3), 0.9), 0.66, 0.10),
                (pitch(hit("impact_metal_light", 3), 0.9), 0.95, 0.07))
    echo = lowpass(blast, 700.0)
    blast = mix((blast, 0.0, 1.0), (echo, 0.19, 0.28), (echo, 0.43, 0.15))
    write("boom", [fade(punchy(blast[: int(3.0 * RATE)], 4.0), 1.6)], 1.0)

    # ---- brass and the grenade pin
    casings = []
    for k in (0, 2, 4):
        c = cut(pitch(hit("impact_metal_light", k), 1.9), 0.12)
        casings.append(mix((c, 0.0, 1.0), (pitch(c, 1.08), 0.085, 0.45), (pitch(c, 0.95), 0.145, 0.22)))
    write("casing", casings, 0.28)
    write("pin", [mix((cut(pitch(foley("metal_click"), 1.3), 0.16), 0.0, 0.9), (pitch(foley("metal_latch"), 1.45), 0.07, 1.0))], 0.50)

    with open(os.path.join(OUT, "CREDITS.txt"), "w", encoding="utf-8") as f:
        f.write("Sound effects are built by tools/gen_sounds.py from CC0 (public domain) recordings:\n"
                "- The Free Firearm Sound Library, Still North Media / Ben Jaszczak\n"
                "- Impact Sounds and RPG Audio, Kenney (kenney.nl)\n"
                "- Fantozzi's Footsteps, OpenGameArt\n")


if __name__ == "__main__":
    main()
