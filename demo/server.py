"""Loopback-only query lab. Uses one persistent C++ process and no third-party packages."""
from __future__ import annotations

import argparse
import csv
import gzip
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import io
import json
import math
from pathlib import Path
import subprocess
import tempfile
from threading import Lock
from urllib.parse import parse_qs, urlsplit

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
DATA = HERE / "assets"
JAN = 1704067200000
HOUR = 3600000
END = JAN + 366 * 24 * HOUR


class Engine:
    def __init__(self, binary, workdir):
        raw = gzip.decompress((DATA / "usgs.csv.gz").read_bytes())
        metadata = json.loads((ROOT / "bench/results/usgs.json").read_text(encoding="utf-8"))
        if hashlib.sha256(raw).hexdigest() != metadata["sha256"]:
            raise ValueError("catalog checksum differs from the experiment manifest")
        table = list(csv.DictReader(io.StringIO(raw.decode("utf-8"))))
        with gzip.open(DATA / "usgs.ids.csv.gz", "rt", encoding="utf-8") as src:
            self.ids = {r["id"]: r["usgs_id"] for r in csv.DictReader(src)}
        if len(table) != metadata["rows"] or len(self.ids) != len(table):
            raise ValueError("incomplete event catalog")
        self.points = json.dumps([[float(r["lon"]), float(r["lat"]), int(r["time_ms"]),
                                   float(r["value"])] for r in table], separators=(",", ":")).encode()
        self.count = len(table)
        source = workdir / "input.csv"
        source.write_bytes(raw)
        snapshot = workdir / "index.mri"
        subprocess.run([binary, "build", source, snapshot], check=True, stdout=subprocess.DEVNULL)
        self.engine = subprocess.Popen([binary, "auto", snapshot], text=True, bufsize=1,
                                       stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.lock = Lock()

    def query(self, query_string):
        args = parse_qs(query_string, strict_parsing=True, max_num_fields=6)
        if set(args) != {"lon", "lat", "from", "hours", "min", "km"}:
            raise ValueError("expected six parameters")
        lon, lat, mag, radius = (float(args[k][0]) for k in ("lon", "lat", "min", "km"))
        start, hours = int(args["from"][0]), int(args["hours"][0])
        stop = start + hours * HOUR
        if not (-180 <= lon <= 180 and -90 <= lat <= 90 and 2.5 <= mag <= 8
                and 0 <= radius <= 20050 and 1 <= hours <= 366 * 24 and JAN <= start < stop <= END):
            raise ValueError("query outside the demo domain")
        if not all(map(math.isfinite, (lon, lat, mag, radius))):
            raise ValueError("nonfinite input")
        filters = f"{start} {stop} {mag} 12"
        lines = f"knn {lon} {lat} 5 {filters}\ncount {lon} {lat} {radius} {filters}\n"
        with self.lock:
            self.engine.stdin.write(lines)
            self.engine.stdin.flush()
            nearest = json.loads(self.engine.stdout.readline())
            circle = json.loads(self.engine.stdout.readline())
        for hit in nearest["hits"]:
            hit["source"] = self.ids[hit["id"]]
        return dict(nearest=nearest, circle=circle, rows=self.count)

    def close(self):
        self.engine.stdin.close()
        self.engine.wait(timeout=10)
        self.engine.stdout.close()


def make_handler(engine):
    assets = {"/": ("index.html", "text/html; charset=utf-8"),
              "/style.css": ("style.css", "text/css"),
              "/app.js": ("app.js", "text/javascript"),
              "/http.js": ("http.js", "text/javascript"),
              "/globe.svg": ("globe.svg", "image/svg+xml"),
              "/land.json": ("assets/land.json", "application/json")}

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            try:
                path = urlsplit(self.path)
                if path.path == "/query":
                    data = json.dumps(engine.query(path.query)).encode()
                    mime = "application/json"
                elif path.path == "/points":
                    data, mime = engine.points, "application/json"
                elif path.path in assets:
                    file, mime = assets[path.path]
                    data = (HERE / file).read_bytes()
                else:
                    return self.send_error(404)
            except (ValueError, KeyError):
                return self.send_error(400, "Invalid query")
            except (BrokenPipeError, OSError):
                return self.send_error(503, "Engine unavailable")
            self.send_response(200)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Content-Security-Policy",
                             "default-src 'self'; object-src 'none'; frame-ancestors 'none'")
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            try:
                self.wfile.write(data)
            except (ConnectionResetError, BrokenPipeError):
                pass

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path)
    parser.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()
    candidates = [ROOT / "build" / sub / exe for sub in ("", "Release")
                  for exe in ("meridian", "meridian.exe")]
    binary = args.binary or next((p for p in candidates if p.is_file()), None)
    if not binary:
        parser.error("build the CLI first or pass --binary")
    with tempfile.TemporaryDirectory() as d:
        engine = Engine(binary.resolve(), Path(d))
        try:
            with ThreadingHTTPServer(("127.0.0.1", args.port), make_handler(engine)) as server:
                print(f"Meridian  http://127.0.0.1:{server.server_port}  (Ctrl+C to stop)", flush=True)
                server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            engine.close()


if __name__ == "__main__":
    main()
