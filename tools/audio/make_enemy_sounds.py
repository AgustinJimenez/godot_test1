"""Enemy sounds, synthesised: python tools/audio/make_enemy_sounds.py  ->  assets/sfx/enemies/*.wav (16-bit mono, 44.1 kHz).

A voice is a glottal-ish pulse train whose pitch glides (the source), shaped by formant resonances (the throat and mouth), with breath noise and a slow
tremor on top; hits and swipes are shaped noise and low thumps. Several seeded variants of each so a horde does not repeat itself. Everything is made from
scratch here (no samples, no licence questions).
"""
import os
import wave

import numpy as np
from scipy import signal

SR = 44100
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "sfx", "enemies")


def t_axis(seconds):
    return np.arange(int(SR * seconds)) / SR


def envelope(n, attack=0.05, release=0.3):
    """A simple attack / sustain / release shape over n samples."""
    env = np.ones(n)
    a, r = min(int(SR * attack), n // 2), min(int(SR * release), n // 2)   # (never longer than half the sound)
    if a > 0:
        env[:a] = np.linspace(0, 1, a) ** 1.5
    if r > 0:
        env[-r:] *= np.linspace(1, 0, r) ** 1.5
    return env


def pulse_source(f0_curve, rng, jitter=0.01, shape=3.0):
    """A pulse train (a rough glottal source) following the pitch curve (Hz per sample)."""
    phase = np.cumsum(f0_curve * (1 + rng.normal(0, jitter, len(f0_curve))) / SR)
    saw = (phase % 1.0)
    return (saw ** shape) * 2.0 - 1.0 + 0.3 * np.sin(2 * np.pi * phase)


def formants(x, freqs, qs, gains):
    out = np.zeros_like(x)
    for f, q, g in zip(freqs, qs, gains):
        b, a = signal.iirpeak(f / (SR / 2), q)
        out += g * signal.lfilter(b, a, x)
    return out


def noise(n, rng, low=None, high=None):
    x = rng.normal(0, 1, n)
    if low or high:
        wn = [low / (SR / 2), high / (SR / 2)] if low and high else (low / (SR / 2) if low else high / (SR / 2))
        b, a = signal.butter(2, wn, btype="band" if low and high else ("high" if low else "low"))
        x = signal.lfilter(b, a, x)
    return x


def glide(seconds, points):
    """A curve through (time share, value) points, per sample."""
    n = int(SR * seconds)
    xs = [p[0] * n for p in points]
    ys = [p[1] for p in points]
    return np.interp(np.arange(n), xs, ys)


def tremor(n, rate, depth, rng):
    t = np.arange(n) / SR
    return 1 + depth * np.sin(2 * np.pi * rate * t + rng.uniform(0, 6.28))


def finish(x, name, peak=0.85):
    x = signal.lfilter(*signal.butter(2, 4800 / (SR / 2), btype="low"), x)   # (the synthetic voices are bright: a rotten throat is not)
    x = x / (np.max(np.abs(x)) + 1e-9) * peak
    x = signal.lfilter(*signal.butter(1, 60 / (SR / 2), btype="high"), x)   # no DC rumble
    path = os.path.join(OUT, name + ".wav")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype(np.int16).tobytes())
    print("WROTE", path, "%.2fs" % (len(x) / SR))


# ---------------------------------------------------------------------------- voices

def zombie_groan(seed, length=1.6, low=1.0):
    rng = np.random.default_rng(seed)
    n = int(SR * length)
    f0 = glide(length, [(0, 95 * low), (0.25, 118 * low), (0.7, 80 * low), (1, 55 * low)]) * tremor(n, rng.uniform(4, 7), 0.05, rng)
    src = pulse_source(f0, rng, 0.03, 2.2)
    voiced = formants(src, [520, 840, 2300], [4, 5, 8], [1.0, 0.7, 0.25]) * envelope(n, 0.12, 0.5)
    breath = formants(noise(n, rng), [700, 1800], [2, 3], [0.7, 0.4]) * envelope(n, 0.2, 0.6) * 0.5
    return voiced + breath


def zombie_attack(seed):
    rng = np.random.default_rng(seed)
    length = 0.7
    n = int(SR * length)
    f0 = glide(length, [(0, 190), (0.3, 260), (1, 130)])
    src = pulse_source(f0, rng, 0.06, 1.8)
    return formants(src, [650, 1250, 2700], [3, 4, 6], [1.0, 0.8, 0.5]) * envelope(n, 0.03, 0.3) + formants(noise(n, rng), [1500, 3000], [1.5, 2], [0.8, 0.5]) * envelope(n, 0.02, 0.4) * 0.8


def zombie_hit(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.5)
    thump = np.sin(2 * np.pi * np.cumsum(glide(0.5, [(0, 110), (0.2, 55), (1, 40)])) / SR) * np.exp(-t_axis(0.5) * 14)
    grunt = zombie_groan(seed, 0.35, 1.5)[:n]
    grunt = np.pad(grunt, (0, n - len(grunt)))
    return thump * 1.2 + grunt * 0.7 + noise(n, rng, 200, 3000) * np.exp(-t_axis(0.5) * 40) * 0.5


def zombie_death(seed):
    return zombie_groan(seed, 2.4, 0.8) * np.concatenate([np.ones(int(SR * 0.6)), np.linspace(1, 0.0, int(SR * 1.8))])[:int(SR * 2.4)]


def wolf_growl(seed):
    rng = np.random.default_rng(seed)
    length = 1.5
    n = int(SR * length)
    f0 = glide(length, [(0, 70), (0.5, 90), (1, 65)])
    src = pulse_source(f0, rng, 0.08, 1.5) * tremor(n, 28, 0.35, rng)   # the rattle of a snarl
    return formants(src, [400, 1100, 2400], [3, 4, 6], [1.0, 0.7, 0.3]) * envelope(n, 0.15, 0.4) + noise(n, rng, 800, 5000) * envelope(n, 0.1, 0.4) * 0.15


def wolf_howl(seed):
    rng = np.random.default_rng(seed)
    length = 3.4
    n = int(SR * length)
    f0 = glide(length, [(0, 330), (0.18, 520), (0.7, 560), (1, 360)]) * tremor(n, 5.5, 0.012, rng)
    src = pulse_source(f0, rng, 0.004, 4.0)
    return formants(src, [700, 1400, 2800], [8, 10, 12], [1.0, 0.45, 0.15]) * envelope(n, 0.3, 1.0)


def wolf_snarl_attack(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.45)
    f0 = glide(0.45, [(0, 180), (0.4, 240), (1, 140)])
    src = pulse_source(f0, rng, 0.1, 1.2)
    return (formants(src, [500, 1500], [3, 4], [1.0, 0.6]) + noise(n, rng, 1000, 6000) * 0.4) * envelope(n, 0.02, 0.2)


def wolf_whine(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.7)
    f0 = glide(0.7, [(0, 900), (0.3, 1300), (1, 700)])
    return formants(pulse_source(f0, rng, 0.01, 3.0), [1200, 2500], [6, 8], [1.0, 0.4]) * envelope(n, 0.05, 0.3)


def boar_grunt(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.9)
    f0 = glide(0.9, [(0, 120), (0.3, 105), (1, 85)])
    src = pulse_source(f0, rng, 0.05, 2.0) * (1 + 0.6 * np.sin(2 * np.pi * 9 * t_axis(0.9)))
    return formants(src, [350, 900, 1900], [3, 4, 5], [1.0, 0.6, 0.3]) * envelope(n, 0.05, 0.3) + noise(n, rng, 300, 3500) * envelope(n, 0.05, 0.25) * 0.25


def boar_squeal(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.8)
    f0 = glide(0.8, [(0, 600), (0.2, 1400), (0.6, 1000), (1, 650)]) * tremor(n, 14, 0.05, rng)
    return formants(pulse_source(f0, rng, 0.03, 2.5), [1100, 2600], [4, 6], [1.0, 0.6]) * envelope(n, 0.02, 0.3)


def boar_charge(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.7)
    snort = formants(noise(n, rng), [450, 1500], [2, 3], [1.0, 0.6]) * np.abs(np.sin(2 * np.pi * 7 * t_axis(0.7))) * envelope(n, 0.02, 0.25)
    return snort + boar_grunt(seed)[:n] * 0.6


def bear_roar(seed):
    rng = np.random.default_rng(seed)
    length = 2.0
    n = int(SR * length)
    f0 = glide(length, [(0, 75), (0.2, 110), (0.65, 95), (1, 60)])
    src = pulse_source(f0, rng, 0.06, 1.6) * tremor(n, 22, 0.25, rng)
    return formants(src, [380, 1000, 2100], [3, 4, 5], [1.0, 0.8, 0.4]) * envelope(n, 0.12, 0.6) + noise(n, rng, 500, 4500) * envelope(n, 0.1, 0.6) * 0.3


def bear_swipe(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.6)
    whoosh = noise(n, rng, 300, 4000) * np.sin(np.linspace(0, np.pi, n)) ** 2
    return whoosh * 0.6 + bear_roar(seed)[:n] * 0.5


def bear_grunt(seed):
    return bear_roar(seed)[: int(SR * 0.8)] * np.concatenate([np.ones(int(SR * 0.4)), np.linspace(1, 0, int(SR * 0.4))])


def deer_snort(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.45)
    return formants(noise(n, rng), [900, 2500], [2, 3], [1.0, 0.5]) * (np.exp(-t_axis(0.45) * 7)) * envelope(n, 0.01, 0.1)


def deer_call(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 1.1)
    f0 = glide(1.1, [(0, 260), (0.2, 340), (1, 280)]) * tremor(n, 9, 0.04, rng)
    return formants(pulse_source(f0, rng, 0.02, 2.6), [600, 1500, 2800], [5, 6, 8], [1.0, 0.6, 0.2]) * envelope(n, 0.05, 0.5)


def deer_hurt(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.6)
    f0 = glide(0.6, [(0, 520), (0.3, 780), (1, 450)])
    return formants(pulse_source(f0, rng, 0.04, 2.0), [900, 2200], [4, 6], [1.0, 0.5]) * envelope(n, 0.02, 0.25)


# ---------------------------------------------------------------------------- effects

def flesh_hit(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.35)
    t = t_axis(0.35)
    return np.sin(2 * np.pi * np.cumsum(glide(0.35, [(0, 150), (0.3, 70), (1, 50)])) / SR) * np.exp(-t * 18) + noise(n, rng, 300, 2500) * np.exp(-t * 45) * 0.6


def swipe(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.35)
    return noise(n, rng, 1500, 9000) * np.sin(np.linspace(0, np.pi, n)) ** 2


def body_fall(seed):
    rng = np.random.default_rng(seed)
    n = int(SR * 0.7)
    t = t_axis(0.7)
    return np.sin(2 * np.pi * np.cumsum(glide(0.7, [(0, 90), (0.2, 50), (1, 35)])) / SR) * np.exp(-t * 9) + noise(n, rng, 80, 900) * np.exp(-t * 20) * 0.5


def variants(name, fn, count, **kw):
    for i in range(count):
        finish(fn(100 + i * 13, **kw) if kw else fn(100 + i * 13), "%s_%d" % (name, i + 1))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    variants("zombie_idle", zombie_groan, 3)
    variants("zombie_alert", zombie_attack, 2)
    variants("zombie_attack", zombie_attack, 3)
    variants("zombie_hit", zombie_hit, 3)
    variants("zombie_death", zombie_death, 2)
    variants("wolf_idle", wolf_whine, 2)
    variants("wolf_alert", wolf_howl, 2)
    variants("wolf_attack", wolf_snarl_attack, 3)
    variants("wolf_hit", wolf_whine, 2)
    variants("wolf_death", wolf_whine, 2)
    variants("wolf_growl", wolf_growl, 2)
    variants("boar_idle", boar_grunt, 3)
    variants("boar_alert", boar_charge, 2)
    variants("boar_attack", boar_squeal, 2)
    variants("boar_hit", boar_squeal, 2)
    variants("boar_death", boar_squeal, 2)
    variants("bear_idle", bear_grunt, 2)
    variants("bear_alert", bear_roar, 2)
    variants("bear_attack", bear_swipe, 3)
    variants("bear_hit", bear_grunt, 2)
    variants("bear_death", bear_roar, 2)
    variants("deer_idle", deer_snort, 3)
    variants("deer_alert", deer_call, 2)
    variants("deer_attack", deer_hurt, 2)
    variants("deer_hit", deer_hurt, 2)
    variants("deer_death", deer_hurt, 2)
    variants("hit_flesh", flesh_hit, 3)
    variants("swipe", swipe, 3)
    variants("body_fall", body_fall, 2)
