"""Render a listening preview from the production buzzer driver's PWM trace.

Run tools/render_preview.py first to test the driver and write sound-trace.csv.
This is an approximation; the board's buzzer/enclosure also affect its sound.
"""
from pathlib import Path
import array
import csv
import math
import wave

ROOT = Path(__file__).resolve().parents[1]
TRACE = ROOT / "build/ui-preview/sound-trace.csv"
OUT = ROOT / "build/audio-preview"
RATE = 44100


def render(rows):
    result = array.array("h")
    phase = 0.0
    for row in rows:
        ms, period, compare = (int(row[key]) for key in ("ms", "period", "compare"))
        frequency = 100000 / period
        duty = compare / period
        # First harmonics of centered PWM; suppress unhelpful high harmonics.
        harmonics = range(1, min(6, int(9000 / frequency)) + 1)
        coefficients = [(n, 2 * math.sin(math.pi * n * duty) / (math.pi * n))
                        for n in harmonics]
        for _ in range((ms + 1) * RATE // 1000 - ms * RATE // 1000):
            phase = (phase + frequency / RATE) % 1.0
            value = sum(c * math.cos(2 * math.pi * n * (phase - duty / 2))
                        for n, c in coefficients) if compare else 0
            result.append(round(max(-1, min(1, value * 0.65)) * 32767))
    return result


def save(path, samples):
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(RATE)
        # WAV PCM is little-endian; array uses native byte order.
        import sys
        if sys.byteorder != "little":
            samples = samples[:]
            samples.byteswap()
        wav.writeframes(samples.tobytes())


def main():
    if not TRACE.is_file():
        raise SystemExit("Run python tools/render_preview.py first.")
    OUT.mkdir(parents=True, exist_ok=True)
    cues = {}
    with TRACE.open(newline="") as file:
        for row in csv.DictReader(file):
            cues.setdefault(row["cue"], []).append(row)
    combined = array.array("h")
    for name, rows in cues.items():
        samples = render(rows)
        save(OUT / (name + ".wav"), samples)
        combined.extend(samples)
    target = OUT / "NeonBreaker-sound-preview.wav"
    save(target, combined)
    print(f"Sound preview: {target} ({len(combined) / RATE:.1f} seconds, {len(cues)} cues)")


if __name__ == "__main__":
    main()
