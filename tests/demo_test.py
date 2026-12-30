"""Exercise the HTTP adapter, its C++ subprocess and the frozen catalog together."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sys
import tempfile
from threading import Thread
import urllib.error
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from demo.server import Engine, ThreadingHTTPServer, make_handler

CASES = [
    ("lon=121.56&lat=24&from=1711152000000&hours=720&min=3.5&km=1000", "hybrid", 207),
    ("lon=179.9&lat=-18&from=1704067200000&hours=8784&min=3.5&km=1000", "spatial", 1555),
    ("lon=179.9&lat=-18&from=1704067200000&hours=1&min=3.5&km=1000", "time_slice", 0),
]


def check(base, case):
    query, plan, count = case
    with urllib.request.urlopen(base + "/query?" + query, timeout=12) as resp:
        answer = json.load(resp)
    assert answer["rows"] == 24954
    assert answer["nearest"]["plan"] == plan
    assert answer["circle"]["matches"] == count
    assert all(hit["source"] for hit in answer["nearest"]["hits"])


def run(binary):
    with tempfile.TemporaryDirectory() as folder:
        engine = Engine(binary, Path(folder))
        with ThreadingHTTPServer(("127.0.0.1", 0), make_handler(engine)) as server:
            base = f"http://127.0.0.1:{server.server_port}"
            worker = Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                with ThreadPoolExecutor(max_workers=4) as pool:
                    list(pool.map(lambda case: check(base, case), CASES * 4))
                for path, code in (("/query?lon=180", 400), ("/../README.md", 404),
                                   ("/query?" + CASES[0][0].replace("121.56", "nan"), 400)):
                    try:
                        urllib.request.urlopen(base + path, timeout=5).close()
                    except urllib.error.HTTPError as ex:
                        assert ex.code == code
                    else:
                        raise AssertionError(f"expected {code} from {path}")
            finally:
                server.shutdown()
                worker.join()
                engine.close()


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve())
