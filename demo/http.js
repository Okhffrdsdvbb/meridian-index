'use strict';

async function openCatalog() {
  async function read(path) {
    const res = await fetch(path);
    if (!res.ok) throw new Error('Query failed (' + res.status + ')');
    return res.json();
  }
  const [land, points] = await Promise.all([read('/land.json'), read('/points')]);
  return {land, points, engine: 'C++', query: q => read('/query?' + new URLSearchParams(q))};
}
