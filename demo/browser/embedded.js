'use strict';

async function openEmbedded(factory, {points, ids, land}) {
  const mod = await factory();
  if (points.length !== ids.length) throw new Error('Catalog size mismatch');
  for (const [lon, lat, time, mag] of points) {
    if (!mod._append_row(lon, lat, time, mag)) throw new Error('Invalid catalog row');
  }
  if (!mod._prepare_index()) throw new Error('Catalog could not be opened');
  return {
    land, points, engine: 'C++ / Wasm',
    query({lon, lat, from, hours, min, km}) {
      const addr = mod._run_query(lon, lat, from, hours, min, km);
      if (!addr) throw new Error('Query outside the demo domain');
      const result = JSON.parse(mod.UTF8ToString(addr));
      for (const hit of result.nearest.hits) hit.source = ids[hit.id];
      return result;
    }
  };
}

function openCatalog() {
  return openEmbedded(MeridianModule, JSON.parse(document.getElementById('catalog').textContent));
}

if (typeof module !== 'undefined' && module.exports) module.exports = openEmbedded;
