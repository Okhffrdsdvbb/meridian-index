"""Black-box checks against an independent latitude/longitude haversine oracle."""
from __future__ import annotations

import csv
import json
import math
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import zlib

CLI = str(Path(sys.argv[1]).resolve())


def cli(*args, stdin=None, ok=True):
    run = subprocess.run([CLI, *map(str, args)], input=stdin, text=True,
                         capture_output=True, timeout=40)
    if (run.returncode == 0) != ok:
        raise AssertionError((args, run.returncode, run.stderr))
    return [json.loads(line) for line in run.stdout.splitlines()]


def haversine(a, b):
    x1, y1, x2, y2 = map(math.radians, (*a, *b))
    h = math.sin((y1 - y2) / 2) ** 2 + math.cos(y1) * math.cos(y2) * math.sin((x1 - x2) / 2) ** 2
    return 12742.0176 * math.asin(math.sqrt(min(1, h)))


def test(root):
    rng = random.Random(921)
    data = [(2**63 + i, rng.randint(-400, 400), rng.uniform(-180, 180),
             rng.uniform(-90, 90), rng.randint(-4, 15)) for i in range(720)]
    source, snapshot = root / "input.csv", root / "tree.mri"
    with source.open("w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerow(["id", "time_ms", "lon", "lat", "value"])
        writer.writerows(data)
    built, = cli("build", source, snapshot, 7, 2.5)
    assert built["rows"] == len(data)
    assert cli("info", snapshot)[0] == built
    blob = snapshot.read_bytes()
    assert blob[:8] == b"MRDN0001"
    assert struct.unpack("<IId", blob[8:24]) == (len(data), 7, 2.5)
    assert zlib.crc32(blob[8:-4]) == struct.unpack("<I", blob[-4:])[0]
    cli("build", source, snapshot, ok=False)
    commands, expected = [], []
    for trial in range(360):
        q = (rng.uniform(-180, 180), rng.uniform(-90, 90))
        if trial < 4:
            q = [(180, 0), (10, 90), (-180, 0), (-90, -90)][trial]
        lo, hi = sorted((rng.randint(-420, 420), rng.randint(-420, 420)))
        minimum, maximum = sorted((rng.randint(-4, 15), rng.randint(-4, 15)))
        k, radius = rng.randint(1, 25), rng.uniform(0, 20100)
        candidates = sorted((haversine(q, (lon, lat)), i) for i, t, lon, lat, v in data
                            if lo <= t < hi and minimum <= v <= maximum)
        for verb, arg in (("knn", k), ("count", radius)):
            commands.append(" ".join(map(str, (verb, *q, arg, lo, hi, minimum, maximum))))
        expected.extend([candidates[:k], sum(d <= radius for d, _ in candidates)])
    answers = cli("batch", snapshot, stdin="\n".join(commands) + "\n")
    planned = cli("auto", snapshot, stdin="\n".join(commands) + "\n")
    assert len(answers) == len(planned) == len(expected)
    for normal, adaptive in zip(answers, planned):
        if "hits" in normal:
            assert normal["hits"] == adaptive["hits"]
            assert "plan" in adaptive and 0 <= adaptive["eligible_by_time"] <= len(data)
        else:
            assert adaptive == normal
    for ans, truth in zip(answers, expected):
        w = ans["work"]
        assert sum(w[key] for key in ("filtered", "outside", "summarized", "inspected")) == len(data)
        if isinstance(truth, int):
            assert ans["matches"] == truth
        else:
            assert len(ans["hits"]) == len(truth)
            for hit, (km, i) in zip(ans["hits"], truth):
                assert str(i) == hit["id"]
                assert math.isclose(km, hit["km"], abs_tol=1e-7)
    for args in (("knn", 0, 0, -1), ("count", 0, 0, "NaN"), ("count", 0, 0, 1, 2, 1),
                 ("knn", 1, 2, "2x"), ("knn", 90, 91, 1), ("count", 1, 1, "inf")):
        cli(args[0], snapshot, *args[1:], ok=False)
    for row in ("1,0,90,0", "1,0,180,90,0,3", "3,0,1,2,NaN", "0,,1,1,0"):
        source.write_text("id,time_ms,lon,lat,value\n" + row + "\n", encoding="utf-8")
        cli("build", source, root / "bad.mri", ok=False)

    # Corrupt a coordinate but repair the checksum. Semantic validation still applies.
    broken = bytearray(blob)
    struct.pack_into("<d", broken, 24 + 16, 500)
    struct.pack_into("<I", broken, len(broken)-4, zlib.crc32(broken[8:-4]))
    snapshot.write_bytes(broken)
    cli("info", snapshot, ok=False)
    print(f"{len(answers)} independent reference queries and parser checks passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        test(Path(directory))
