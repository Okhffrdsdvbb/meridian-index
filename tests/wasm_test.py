"""Compare the shipped Wasm build and the persistent native query process."""
import argparse
import json
import math
from pathlib import Path
import random
import subprocess
import sys
import tempfile
from urllib.parse import urlencode

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from demo.server import Engine, JAN, HOUR


def requests():
    def query(x, y, offset, length, mag, radius):
        return dict(lon=x, lat=y, **{"from": JAN + offset * HOUR}, hours=length, min=mag, km=radius)

    yield query(121.56, 24, 1968, 720, 3.5, 1000)
    yield query(179.9, -18, 0, 8784, 3.5, 1000)
    yield query(179.9, -18, 0, 1, 3.5, 1000)
    yield query(0, 0, 8783, 1, 8, 0)
    for lon in (-180, 180):
        for lat in (-90, 0, 90):
            yield query(lon, lat, 0, 8784, 2.5, 20050)
    rng = random.Random(364)
    for _ in range(246):
        length = rng.choice([1, 24, 168, 720, 1440, 3600, 8784])
        yield query(rng.uniform(-180, 180), rng.uniform(-90, 90), rng.randrange(8785 - length),
                    length, rng.randint(25, 75) / 10, rng.randint(0, 20050))


def compare(got, want):
    assert got["rows"] == want["rows"] == 24954
    assert got["circle"]["matches"] == want["circle"]["matches"]
    a, b = got["nearest"], want["nearest"]
    assert a["plan"] == b["plan"]
    assert a["eligible_by_time"] == b["eligible_by_time"]
    for x, y in zip(a["hits"], b["hits"], strict=True):
        for key in ("id", "source", "time_ms", "value", "lon", "lat"):
            assert x[key] == y[key], (key, x, y)
        assert math.isclose(x["km"], y["km"], abs_tol=1e-6, rel_tol=0), (x, y)
    # Library partition order may differ between platforms, so check accounting
    # independently rather than requiring the same number of node visits.
    for result in (got, want):
        for key in ("nearest", "circle"):
            w = result[key]["work"]
            assert sum(w[k] for k in ("filtered", "outside", "summarized", "inspected")) == result["rows"]
            assert 0 <= w["distances"] <= w["inspected"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    parser.add_argument("--dir", type=Path, default=ROOT / "build/browser")
    args = parser.parse_args()
    queries = list(requests())
    output = subprocess.run(["node", ROOT / "tests/wasm_runner.js", args.dir.resolve()],
                            text=True, input=json.dumps(queries), stdout=subprocess.PIPE,
                            check=True, timeout=60)
    answers = json.loads(output.stdout)
    with tempfile.TemporaryDirectory() as folder:
        engine = Engine(args.cli.resolve(), Path(folder))
        try:
            for q, got in zip(queries, answers, strict=True):
                try:
                    compare(got, engine.query(urlencode(q)))
                except AssertionError:
                    print("Mismatch for", q, file=sys.stderr)
                    raise
        finally:
            engine.close()
    assert {r["nearest"]["plan"] for r in answers} == {"spatial", "hybrid", "time_slice"}
    assert answers[0]["circle"]["matches"] == 207
    assert answers[1]["circle"]["matches"] == 1555
    assert not answers[3]["nearest"]["hits"]
    print(f"{len(queries)} paired native/Wasm searches passed (kNN and radius each)")


if __name__ == "__main__":
    main()
