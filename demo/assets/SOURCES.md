# Data provenance

**Events.** Source of seismic data is the U.S. Geological Survey, Earthquake Catalog (ComCat). The [download script](../../tools/fetch_usgs.py) requests earthquake events of magnitude at least 2.5 in UTC 2024 and excludes the next year's boundary. [Original request URLs, raw response hashes and normalized CSV digest](../../bench/results/usgs.json) describe the exact extraction.

The compressed tables hold numerical facts and source IDs only. The numeric key is local to this snapshot. Use `usgs.ids.csv.gz` to trace records back to the catalog. The live catalog may be revised. Distribution reflects the reporting network as well as seismic activity. Do not treat this data as a uniform hazard sample. No USGS endorsement is implied.

- [USGS event API](https://earthquake.usgs.gov/fdsnws/event/1/)
- [USGS data credits](https://www.usgs.gov/information-policies-and-instructions/acknowledging-or-crediting-usgs)

**Land.** [Natural Earth](https://www.naturalearthdata.com/downloads/110m-physical-vectors/), 1:110m land polygons, archive version 4.1.0. The [public-domain source](https://www.naturalearthdata.com/about/terms-of-use/) was converted to rings in decimal degrees, rounded to three decimals. These simplified polygons are for display only.

To rebuild the demo assets after fetching the catalog, download [ne_110m_land.zip](https://naturalearth.s3.amazonaws.com/110m_physical/ne_110m_land.zip), then run `python tools/pack_demo.py path/to/ne_110m_land.zip`. The script pins the source digest. Refresh the experiment manifest and measurements separately if the catalog changes.
