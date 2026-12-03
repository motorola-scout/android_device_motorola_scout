# SPDX-License-Identifier: Apache-2.0

"""Convert the MIT KEMAR diffuse.zip to the Scout renderer's 48 kHz table."""

import argparse
import bisect
import io
import math
from pathlib import Path
import re
import struct
import wave
import zipfile

ELEVATIONS = (-40, -20, 0, 20, 40, 60, 80, 90)
TAPS = 96
RATIO = 48000 / 44100


def read_response(data):
    with wave.open(io.BytesIO(data)) as wav:
        if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(),
                wav.getnframes()) != (2, 2, 44100, 128):
            raise ValueError("Unexpected MIT KEMAR WAV format")
        pcm = struct.unpack("<256h", wav.readframes(128))
    for ear in range(2):
        samples = pcm[ear::2]
        peak = max(map(abs, samples))
        onset = next(i for i, sample in enumerate(samples) if abs(sample) >= peak * 0.14)
        # Preserve a short onset lead-in. Store the rest of the delay separately
        # so interpolating adjacent directions does not smear the direct arrival.
        delay = max(0, onset - 4)
        taps = []
        for tap in range(TAPS):
            x = delay + tap / RATIO
            value = 0.0
            for i in range(max(0, math.ceil(x - 8)), min(128, math.floor(x + 8) + 1)):
                t = x - i
                sinc = math.sin(math.pi * t) / (math.pi * t) if t else 1.0
                value += samples[i] * sinc * (0.5 + 0.5 * math.cos(math.pi * t / 8))
            taps.append(value * min(1.0, (TAPS - 1 - tap) / 12))
        yield [delay * RATIO * 256, *taps]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    rings = {elevation: {} for elevation in ELEVATIONS}
    with zipfile.ZipFile(args.archive) as archive:
        for filename in archive.namelist():
            match = re.fullmatch(r"elev-?\d+/H(-?\d+)e(\d{3})a\.wav", filename)
            if match:
                elevation, azimuth = map(int, match.groups())
                if elevation in rings:
                    rings[elevation][azimuth] = list(read_response(archive.read(filename)))
    with args.output.open("wb") as output:
        for ring in rings.values():
            angles = sorted(ring)
            for azimuth in range(0, 181, 15):
                lower = max(0, bisect.bisect_right(angles, azimuth) - 1)
                upper = min(lower + 1, len(angles) - 1)
                lo, hi = angles[lower], angles[upper]
                weight = (azimuth - lo) / (hi - lo) if hi != lo else 0.0
                for low, high in zip(ring[lo], ring[hi]):
                    values = [max(-32768, min(32767, round(a + (b - a) * weight)))
                              for a, b in zip(low, high)]
                    output.write(struct.pack("<97h", *values))


if __name__ == "__main__":
    main()
