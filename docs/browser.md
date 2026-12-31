# One file, two execution environments

[Download the offline map](https://github.com/Okhffrdsdvbb/meridian-index/releases/latest/download/meridian-offline.html) · [Data provenance](../demo/assets/SOURCES.md) · [Native build](../README.md#build-the-native-version)

The offline map embeds a native C++ implementation compiled to WebAssembly. Open it in a modern browser as a local file. It has no service worker, backend or external runtime dependency. The page policy disables network connections. Clicking an event ID opens the corresponding USGS page in another tab.

## Reproduce the build

Activate [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) 7.0.5. From the repository root, with Python 3.10+ and the native C++ toolchain available, run the following commands. The SDK provides Node.js for the comparison test.

~~~sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target meridian-cli --config Release --parallel 2
python3 tools/build_browser.py
python3 tests/wasm_test.py build/meridian
~~~

On Windows use `python`, and pass `build/meridian.exe` or `build/Release/meridian.exe` as appropriate. On Linux and macOS, use the native `cmake` for the first two commands. Only the bundle step invokes `em++`.

Copy just `build/browser/meridian-offline.html`. A sibling `.sha256` file records its digest. It detects a damaged copy when compared with a trusted digest. Different SDK builds can produce different bytes.

## Where the two versions meet

1. [The packer](../tools/build_browser.py) checks the normalized USGS catalog digest and dense IDs. It inlines numerical records, source IDs, land polygons, styles, scripts and the compiled module. No native binary, credentials or build directories enter the HTML.
2. [The bridge](../demo/browser/adapter.cpp) accepts one row at a time while opening the file. It checks the finite coordinates and integral millisecond range before converting them. Event IDs follow the frozen catalog's row order. All 2024 millisecond values fit exactly in JavaScript numbers.
3. Both paths use `meridian::Catalog::nearest`, `Index::count` and [one JSON writer](../src/response.hpp). The native demo opens an index snapshot in a persistent process. The browser builds its own in memory. The [JavaScript adapter](../demo/browser/embedded.js) copies the result string immediately, then resolves its source IDs.
4. The same [map and plan display](../demo/app.js) consumes both sources. Query and rendering work share the browser's main thread. This small offline example is restricted to its bundled 2024 snapshot. The CLI and library support other inputs.

## What the test establishes

[256 deterministic searches](../tests/wasm_test.py) compare the native process with the WebAssembly module running under Node. They cover all three access paths, both poles, both representations of the date line, empty results and randomized filters. Each search compares ordered IDs, attributes, source links, distances within 0.000001 km, plan, time cardinality and radius count. Each backend must also account for all rows. A different standard library may change tree traversal order.

The test checks that its module and adapter are present in the generated HTML. It also rejects several invalid inputs. It cannot detect a geometry bug common to both builds, so the [independent haversine oracle](../tests/oracle.py) is still part of the native suite. Browser layout and offline behavior can be checked separately by disabling the network, opening the saved file and switching from **Date line → Year** to **1 h**. Expect 1,555 and 0 events respectively within 1,000 km, with the default magnitude threshold.
