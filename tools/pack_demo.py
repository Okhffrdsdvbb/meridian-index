"""Rebuild the public, offline demo inputs from an official shapefile and ComCat CSV."""
import argparse
import gzip
import hashlib
import io
import json
from pathlib import Path
import struct
import zipfile

LAND_SHA256 = "1926c621afd6ac67c3f36639bb1236134a48d82226dc675d3e3df53d02d2a3de"


def outlines(raw):
    """Read the Polygon records of ne_110m_land.shp, in lon/lat coordinates."""
    f = io.BytesIO(raw)
    f.seek(100)
    polygons = []
    while header := f.read(8):
        _, words = struct.unpack(">ii", header)
        record = f.read(2 * words)
        if struct.unpack_from("<i", record)[0] != 5:
            raise ValueError("expected ESRI Polygon records")
        parts, n = struct.unpack_from("<ii", record, 36)
        offsets = (*struct.unpack_from(f"<{parts}i", record, 44), n)
        coords = [[round(x, 3), round(y, 3)] for x, y in
                  struct.iter_unpack("<dd", record[44 + 4 * parts:])]
        polygons.append([coords[a:b] for a, b in zip(offsets, offsets[1:])])
    return polygons


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("land_zip", type=Path)
    args = p.parse_args()
    if hashlib.sha256(args.land_zip.read_bytes()).hexdigest() != LAND_SHA256:
        raise ValueError("expected Natural Earth ne_110m_land.zip at the documented revision")
    with zipfile.ZipFile(args.land_zip) as z:
        world = outlines(z.read("ne_110m_land.shp"))
    dst = Path("demo/assets")
    dst.mkdir(exist_ok=True, parents=True)
    (dst / "land.json").write_text(json.dumps(world, separators=(",", ":")) + "\n", encoding="utf-8", newline="\n")
    for filename in ("usgs.csv", "usgs.ids.csv"):
        raw = (Path("data") / filename).read_bytes()
        with (dst / (filename + ".gz")).open("wb") as out:
            with gzip.GzipFile(filename="", fileobj=out, mode="wb", mtime=0) as archive:
                archive.write(raw)
    print(f"Packed {len(world)} polygons and two catalog tables in {dst}")


if __name__ == "__main__":
    main()
