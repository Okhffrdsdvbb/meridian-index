"""Render an accessible SVG directly from the checked-in measurements."""
import csv
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
colors = ["#657f84", "#b76014", "#6258a7", "#007e68"]
names = ["Time scan", "Spatial tree", "Hybrid tree", "Adaptive"]
engines = ["time_scan", "spatial", "hybrid", "adaptive"]
windows = ["hour", "day", "month", "year"]
labels = ["1 hour", "1 day", "30 days", "Full year"]


def emit():
    with (ROOT / "bench/results/million.csv").open(encoding="utf-8") as f:
        data = {(r["window"], r["engine"]): float(r["p50_us"]) for r in csv.DictReader(f)}
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="1030" height="478" viewBox="0 0 1030 478" role="img" aria-labelledby="title desc">',
           '<title id="title">Which plan wins at a million points?</title>',
           '<desc id="desc">Median query time on a log scale. See the CSV for all measurements.</desc>',
           '<rect width="100%" height="100%" rx="12" fill="#f6f6f0"/>',
           '<g font-family="Arial, sans-serif" fill="#163233">',
           '<text x="36" y="45" font-size="25" font-weight="bold">A different plan for each time window</text>',
           '<text x="36" y="76" font-size="16">1,000,000 synthetic events · k = 10 · median query time in µs · lower is better</text>']

    def axis(value):
        return 192 + 184 * math.log10(value)

    for i, name in enumerate(names):
        x = 192 + i * 183
        out += [f'<circle cx="{x}" cy="116" r="6" fill="{colors[i]}"/>',
                f'<text x="{x+13}" y="121" font-size="16">{name}</text>']
    for i in range(5):
        x = axis(10**i)
        out += [f'<path d="M{x} 141V415" stroke="#c9d1c9" stroke-dasharray="4 4"/>',
                f'<text x="{x}" y="446" text-anchor="middle" font-size="15">{10**i:,}</text>']
    for i, window in enumerate(windows):
        y = 173 + i*70
        out += [f'<text x="36" y="{y+6}" font-size="18">{labels[i]}</text>',
                f'<path d="M192 {y}H928" stroke="#d4dbd3"/>']
        for j, engine in enumerate(engines):
            value = data[window, engine]
            x = axis(value)
            cy = y + (j-1.5) * 13
            radius = 6 if j == 3 else 5
            out.append(f'<circle cx="{x:.2f}" cy="{cy}" r="{radius}" fill="{colors[j]}"><title>{names[j]} · {value:,.1f} µs</title></circle>')
            if j == 3:
                out.append(f'<text x="{x+12:.2f}" y="{cy+5}" font-size="15" font-weight="bold" fill="{colors[j]}">{value:,.1f}</text>')
    out += ['<text x="36" y="446" font-size="14">Log scale</text>', '</g>', '</svg>']
    (ROOT / "docs/latency.svg").write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    emit()
