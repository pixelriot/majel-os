"""Synthetic speech for the local wake word tests. No recordings.

A crude source-filter model: a harmonic voice with formant envelopes for
vowels and nasals, band noise for plosives and fricatives. It only has to give
the detector words with distinct spectra over time. It proves nothing about
real voices; that needs the device test.
"""
import numpy as np

RATE = 48000
# Formants (F1, F2, F3) in Hz.
VOWEL = {
    'a': (750, 1300, 2500), 'e': (400, 2100, 2700), 'E': (550, 1800, 2500),
    'i': (280, 2250, 3000), 'o': (400, 750, 2400), 'O': (500, 900, 2500),
    'u': (300, 780, 2200), 'U': (350, 900, 2300), '6': (650, 1300, 2500),
    '@': (500, 1500, 2500), '2': (400, 1450, 2200), 'j': (280, 2200, 3000),
    'l': (350, 1100, 2700), 'm': (250, 1000, 2500), 'n': (250, 1500, 2500),
    'r': (550, 1200, 2300),
}
WEAK = {'m': .25, 'n': .25, 'l': .5, 'j': .5, 'r': .5}
# Noise bands (low, high) in Hz and level for unvoiced sounds.
NOISE = {'k': (1500, 3200, .5), 'p': (400, 1800, .45), 't': (3500, 6500, .5),
         's': (4000, 9000, .35), 'S': (2000, 5000, .4), 'f': (1500, 8000, .12),
         'h': (500, 4000, .1), 'd': (2500, 5000, .2), 'g': (1200, 3000, .3), 'b': (300, 1500, .3),
         'z': (4000, 9000, .3)}
PLOSIVE = set('kptdgb')
# Default durations in ms.
LENGTH = {'O': 90, 'o': 110, 'u': 150, 'U': 80, 'a': 120, 'e': 110, 'E': 90, 'i': 110,
          '6': 120, '@': 60, '2': 110, 'j': 50, 'l': 60, 'm': 70, 'n': 60, 'r': 60,
          's': 110, 'S': 110, 'f': 90, 'h': 60, 'z': 100}

WORDS = {
    'computer': 'kOmpjut6',
    'zeig mir den ram': 'zaigmi6denram',
    'zeig die cpu': 'zaigdizepeu',
    'wie spaet ist es': 'viSpEtistEs',
    'kompott': 'kOmpOt',
    'kassette': 'kasEt@',
    'hallo majel': 'halomajEl',
    'mama ruft': 'mamaruft',
    'kopfhoerer': 'kOpfh2r6',
    'mein': 'main',
    'ist kaputt': 'istkapUt',
    'konfetti': 'kOnfEti',
}

def phones(word):
    # 'v' is spoken as f, a diphthong such as ai is simply a then i.
    return ['f' if ch == 'v' else ch for ch in word]

def say(word, rng, speed=1.0, f0=120.0, shift=1.0, level=8000.0):
    """One word as float samples at 48 kHz."""
    seq = phones(WORDS.get(word, word))
    voice = []      # per-sample (F1, F2, F3, gain) targets for the harmonic part
    noise = []
    for p in seq:
        if p in PLOSIVE:
            closure = int(RATE * .045 * speed)
            burst = int(RATE * .025 * speed)
            voice.append(np.zeros((closure + burst, 4)))
            lo, hi, lv = NOISE[p]
            noise.append((len(np.concatenate(voice)) - burst, burst, lo, hi, lv))
            continue
        n = int(RATE * LENGTH.get(p, 80) / 1000 * speed * rng.uniform(.9, 1.1))
        if p in NOISE:
            voice.append(np.zeros((n, 4)))
            lo, hi, lv = NOISE[p]
            noise.append((len(np.concatenate(voice)) - n, n, lo, hi, lv))
            continue
        f = VOWEL[p]
        seg = np.empty((n, 4))
        seg[:, 0:3] = np.array(f) * shift
        seg[:, 3] = WEAK.get(p, 1.0)
        voice.append(seg)
    track = np.concatenate(voice)
    total = len(track)
    # Smooth formant and gain transitions over 15 ms.
    k = int(RATE * .015)
    kernel = np.ones(k) / k
    for c in range(4):
        track[:, c] = np.convolve(np.pad(track[:, c], (k // 2, k - k // 2 - 1), mode='edge'), kernel, 'valid')
    t = np.arange(total) / RATE
    pitch = f0 * (1 + .06 * np.sin(2 * np.pi * 3 * t)) * (1 - .1 * t / max(t[-1], 1e-3))
    phase = 2 * np.pi * np.cumsum(pitch) / RATE
    out = np.zeros(total)
    # Evaluate the envelope every 2.5 ms for speed.
    step = 120
    idx = np.arange(0, total, step)
    for h in range(1, 45):
        fh = h * pitch[idx]
        amp = np.zeros(len(idx))
        for c, bw in ((0, 80), (1, 110), (2, 160)):
            amp += 1 / (1 + ((fh - track[idx, c]) / bw) ** 2) * (1.0 if c == 0 else .7 if c == 1 else .4)
        amp *= track[idx, 3] * (fh < 7000) / h ** .3
        out += np.interp(np.arange(total), idx, amp) * np.sin(h * phase)
    for start, n, lo, hi, lv in noise:
        white = rng.standard_normal(n)
        spec = np.fft.rfft(white)
        freqs = np.fft.rfftfreq(n, 1 / RATE)
        spec[(freqs < lo) | (freqs > hi)] = 0
        burst = np.fft.irfft(spec, n)
        burst /= max(np.abs(burst).max(), 1e-9)
        ramp = np.minimum(1, np.minimum(np.arange(n), n - np.arange(n)) / (RATE * .004))
        out[start:start + n] += burst * ramp * lv * 4
    out /= max(np.abs(out).max(), 1e-9)
    return out * level

def utterance(words, rng, gap=0.0, **voice):
    """Words spoken without pause (gap=0) or with a pause in seconds."""
    parts = []
    for w in words:
        parts.append(say(w, rng, **voice))
        if gap:
            parts.append(np.zeros(int(RATE * gap)))
    return np.concatenate(parts)

def speaker(rng):
    """Small variation of one speaker per utterance."""
    return dict(speed=rng.uniform(.88, 1.12), f0=rng.uniform(108, 132),
                shift=rng.uniform(.97, 1.03), level=rng.uniform(3000, 12000))

def room(seconds, rng, level=40.0):
    return rng.standard_normal(int(RATE * seconds)) * level

def stereo(x, rng, noise=40.0):
    """Add room noise and pack as S16_LE stereo bytes, right channel at half."""
    x = x + rng.standard_normal(len(x)) * noise
    x = np.clip(np.round(x), -32768, 32767).astype('<i2')
    out = np.empty(2 * len(x), '<i2')
    out[0::2] = x
    out[1::2] = x // 2
    return out.tobytes()
