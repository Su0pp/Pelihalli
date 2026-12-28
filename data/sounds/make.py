#!/usr/bin/env python3
"""Makes the two chimes Pelihalli plays for achievements. Needs numpy and ffmpeg."""
import os
import subprocess

import numpy as np

RATE = 48000
HERE = os.path.dirname(os.path.abspath(__file__))


def bell(freq, length, bright=1.0):
    """A soft struck bar: the higher partials fade first."""
    t = np.arange(int(RATE * length)) / RATE
    out = np.zeros_like(t)
    for ratio, level, fade in ((1, 1.0, 2.6), (2.0, 0.30, 4.5), (2.76, 0.22 * bright, 7.0), (5.4, 0.10 * bright, 13.0)):
        out += level * np.exp(-fade * t) * np.sin(2 * np.pi * freq * ratio * t)
    return out * np.minimum(1, t / 0.004)


def pad(freqs, length):
    """A quiet chord that swells and goes."""
    t = np.arange(int(RATE * length)) / RATE
    out = sum(np.sin(2 * np.pi * f * t) + 0.5 * np.sin(2 * np.pi * f * 1.003 * t) for f in freqs)
    return out / len(freqs) * np.sin(np.pi * np.minimum(1, t / length)) ** 1.5


def mix(length, parts):
    """parts: (start in seconds, sound, level, place from -1 left to 1 right)"""
    out = np.zeros((int(RATE * length), 2))
    for start, sound, level, place in parts:
        a = int(start * RATE)
        s = sound[: len(out) - a] * level
        out[a:a + len(s), 0] += s * np.cos((place + 1) * np.pi / 4)
        out[a:a + len(s), 1] += s * np.sin((place + 1) * np.pi / 4)
    # A small room: a few quiet echoes, crossed over
    wet = np.zeros_like(out)
    for delay, level in ((0.043, 0.22), (0.071, 0.17), (0.113, 0.12), (0.167, 0.08), (0.241, 0.05)):
        d = int(delay * RATE)
        wet[d:] += out[:-d, ::-1] * level
    out += wet
    end = int(0.35 * RATE)
    out[-end:] *= np.linspace(1, 0, end)[:, None] ** 2
    return out / np.abs(out).max() * 0.7


def save(name, sound):
    data = (sound * 32767).astype("<i2").tobytes()
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", "2", "-i", "-",
                    "-map_metadata", "-1", "-bitexact", os.path.join(HERE, name)], input=data, check=True)


G4, D5, E5, G5, A5, B5, D6, E6, G6, B6 = 392.0, 587.33, 659.26, 783.99, 880.0, 987.77, 1174.66, 1318.51, 1567.98, 1975.53

save("unlocked.flac", mix(1.7, [(0, bell(D5, 1.2, 0.6), 0.55, -0.4), (0.11, bell(A5, 1.4), 0.8, 0.0), (0.11, bell(D6, 1.4, 0.7), 0.35, 0.35)]))
save("rare.flac", mix(2.9, [(0, pad((G4, D5, B5), 2.6), 0.28, 0.0), (0, bell(G5, 1.4, 0.6), 0.5, -0.5), (0.12, bell(B5, 1.4, 0.7), 0.55, -0.15), (0.24, bell(D6, 1.6, 0.8), 0.6, 0.15),
                           (0.42, bell(G6, 2.2), 0.8, 0.0), (0.42, bell(B5, 2.0, 0.5), 0.35, -0.3), (0.42, bell(D6, 2.0, 0.5), 0.35, 0.3),
                           (0.74, bell(B6, 1.4), 0.14, 0.6), (0.86, bell(G6 * 2, 1.2), 0.08, -0.6)]))
