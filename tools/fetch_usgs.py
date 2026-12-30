"""Fetch one historical USGS year, split into quarters to stay below 20,000 events."""
from __future__ import annotations

import argparse
import csv
import datetime as dt
import hashlib
import io
import json
from pathlib import Path
import time
import urllib.parse
import urllib.request

API = "https://earthquake.usgs.gov/fdsnws/event/1/query"


def fetch(url: str) -> bytes:
    for attempt in range(4):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "meridian-index/0.1"})
            with urllib.request.urlopen(req, timeout=90) as response:
                return response.read()
        except OSError:
            if attempt == 3:
                raise
            time.sleep(2 ** attempt)
    raise AssertionError("unreachable")


def collect(year: int, magnitude: float, output: Path) -> None:
    events, requests = {}, []
    for month in (1, 4, 7, 10):
        start = dt.date(year, month, 1)
        end = dt.date(year, month + 3, 1) if month < 10 else dt.date(year + 1, 1, 1)
        params = dict(format="csv", starttime=start, endtime=end, minmagnitude=magnitude,
                      orderby="time-asc", eventtype="earthquake")
        url = API + "?" + urllib.parse.urlencode(params)
        payload = fetch(url)
        rows = list(csv.DictReader(io.StringIO(payload.decode("utf-8-sig"))))
        if len(rows) >= 20000 or not rows:
            raise ValueError(f"Unexpected response size ({len(rows)}). Check API limits.")
        requests.append(dict(url=url, rows=len(rows), sha256=hashlib.sha256(payload).hexdigest()))
        for row in rows:
            instant = dt.datetime.fromisoformat(row["time"].replace("Z", "+00:00"))
            # The service accepts an inclusive end. Give boundary events to the next quarter.
            if not start <= instant.date() < end:
                continue
            ms = round(instant.timestamp() * 1000)
            events[row["id"]] = (ms, row["longitude"], row["latitude"], row["mag"])
        print(f"{start}  {len(rows):,} events", flush=True)

    output.parent.mkdir(parents=True, exist_ok=True)
    ordered = sorted(events.items(), key=lambda t: (t[1][0], t[0]))
    with output.open("w", encoding="utf-8", newline="") as file, \
            output.with_suffix(".ids.csv").open("w", encoding="utf-8", newline="") as mapping:
        writer = csv.writer(file, lineterminator="\n")
        ids = csv.writer(mapping, lineterminator="\n")
        writer.writerow(("id", "time_ms", "lon", "lat", "value"))
        ids.writerow(("id", "usgs_id"))
        for i, (source_id, event) in enumerate(ordered):
            writer.writerow((i, *event))
            ids.writerow((i, source_id))
    meta = dict(source="USGS Earthquake Catalog (ComCat)", year=year, minimum=magnitude,
                rows=len(events), requests=requests, sha256=hashlib.sha256(output.read_bytes()).hexdigest())
    output.with_suffix(".json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(events):,} rows at {output}. SHA-256 {meta['sha256']}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--year", type=int, default=2024)
    parser.add_argument("--minimum", type=float, default=2.5)
    parser.add_argument("--output", type=Path, default=Path("data/usgs.csv"))
    args = parser.parse_args()
    if args.output.suffix != ".csv":
        parser.error("output filename must end in .csv")
    collect(args.year, args.minimum, args.output)
