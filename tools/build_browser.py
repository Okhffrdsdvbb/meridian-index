"""Make a single offline HTML file. Requires Emscripten and Python 3.10+."""
from __future__ import annotations

import argparse
import base64
import csv
import gzip
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
DEMO = ROOT / "demo"


def catalog():
    data = DEMO / "assets"
    meta = json.loads((ROOT / "bench/results/usgs.json").read_text(encoding="utf-8"))
    raw = gzip.decompress((data / "usgs.csv.gz").read_bytes())
    if hashlib.sha256(raw).hexdigest() != meta["sha256"]:
        raise ValueError("USGS catalog digest mismatch")
    points = []
    for i, r in enumerate(csv.DictReader(io.StringIO(raw.decode("utf-8")))):
        if int(r["id"]) != i:
            raise ValueError("The offline bundle expects consecutive numeric IDs")
        points.append([float(r["lon"]), float(r["lat"]), int(r["time_ms"]), float(r["value"])])
    with gzip.open(data / "usgs.ids.csv.gz", "rt", encoding="utf-8") as src:
        source = {int(r["id"]): r["usgs_id"] for r in csv.DictReader(src)}
    if len(points) != meta["rows"] or len(source) != len(points):
        raise ValueError("USGS row count mismatch")
    ids = [source[i] for i in range(len(points))]
    land = json.loads((data / "land.json").read_text(encoding="utf-8"))
    return json.dumps(dict(points=points, ids=ids, land=land), separators=(",", ":"),
                      allow_nan=False).replace("<", r"\u003c")


def inline_script(src):
    if "</script" in src.lower():
        raise ValueError("Unexpected script terminator")
    return "<script>\n" + src + "\n</script>"


def assemble(module: Path):
    def read(name):
        return (DEMO / name).read_text(encoding="utf-8")

    html = read("index.html")
    icon = base64.b64encode((DEMO / "globe.svg").read_bytes()).decode("ascii")
    scripts = [
        '<script type="application/json" id="catalog">' + catalog() + "</script>",
        inline_script(module.read_text(encoding="utf-8")),
        inline_script(read("browser/embedded.js")),
        inline_script(read("app.js")),
    ]
    policy = ("default-src 'none'; img-src data:; style-src 'unsafe-inline'; "
              "script-src 'unsafe-inline' 'wasm-unsafe-eval'; connect-src 'none'; "
              "base-uri 'none'; form-action 'none'")
    substitutions = {
        '<meta charset="utf-8">': '<meta charset="utf-8">\n  '
        f'<meta http-equiv="Content-Security-Policy" content="{policy}">',
        'href="/globe.svg"': f'href="data:image/svg+xml;base64,{icon}"',
        '<link rel="stylesheet" href="style.css">': "<style>\n" + read("style.css") + "</style>",
        '<script src="http.js"></script>\n  <script src="app.js"></script>': "\n".join(scripts),
    }
    for before, after in substitutions.items():
        if html.count(before) != 1:
            raise ValueError("Unexpected HTML template, missing or duplicate " + before)
        html = html.replace(before, after)
    return html.encode("utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/browser")
    args = parser.parse_args()
    folder = args.out.resolve()
    folder.mkdir(parents=True, exist_ok=True)
    em = shutil.which("em++")
    if not em:
        parser.error("em++ missing. Activate emsdk first.")
    module = folder / "meridian.js"
    subprocess.run([em, "-std=c++20", "-O3", "-ffp-contract=off", "-Iinclude", "-Isrc",
                    "src/index.cpp", "src/storage.cpp", "demo/browser/adapter.cpp", "--no-entry",
                    "-sMODULARIZE=1", "-sEXPORT_NAME=MeridianModule", "-sENVIRONMENT=web,node",
                    "-sSINGLE_FILE=1", "-sSINGLE_FILE_BINARY_ENCODE=0", "-sFILESYSTEM=0",
                    "-sALLOW_MEMORY_GROWTH=1", "-sEXPORTED_RUNTIME_METHODS=UTF8ToString",
                    "-sEMIT_EMSCRIPTEN_LICENSE=1", "-o", str(module)], cwd=ROOT, check=True)
    html = assemble(module)
    digest = hashlib.sha256(html).hexdigest()
    path = folder / "meridian-offline.html"
    path.write_bytes(html)
    path.with_suffix(".html.sha256").write_text(f"{digest}  {path.name}\n", encoding="ascii", newline="\n")
    print(f"{path.name}  {len(html):,} bytes  SHA-256 {digest}")


if __name__ == "__main__":
    main()
