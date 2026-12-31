'use strict';

// Use the same module, adapter and data that ship in the single HTML file.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const dir = path.resolve(process.argv[2]);
const modulePath = path.join(dir, 'meridian.js');
const adapterPath = require.resolve('../demo/browser/embedded.js');
const html = fs.readFileSync(path.join(dir, 'meridian-offline.html'), 'utf8');
for (const name of [modulePath, adapterPath, require.resolve('../demo/app.js')]) {
  assert.ok(html.includes(fs.readFileSync(name, 'utf8').replace(/\r\n/g, '\n')), name);
}
assert.doesNotMatch(html, /<script[^>]*\ssrc=|<link[^>]*stylesheet/i);
const data = JSON.parse(html.match(/<script type="application\/json" id="catalog">(.*?)<\/script>/s)[1]);
const factory = require(modulePath);
const open = require(adapterPath);

async function run() {
  const mod = await factory();
  assert.equal(mod._prepare_index(), 0);
  assert.equal(mod._append_row(0, 0, NaN, 4), 0);
  assert.equal(mod._append_row(0, 90.5, 1704067200000, 4), 0);
  const catalog = await open(() => mod, data);
  assert.equal(mod._prepare_index(), 0);
  assert.equal(mod._append_row(0, 0, 1704067200000, 4), 0);
  const requests = JSON.parse(fs.readFileSync(0, 'utf8'));
  for (const bad of [{hours: 0}, {hours: 1.5}, {min: NaN}, {km: -1}, {lat: 91},
                     {from: 1735689600000}, {lon: Infinity}]) {
    assert.throws(() => catalog.query({...requests[0], ...bad}), /outside/);
  }
  process.stdout.write(JSON.stringify(requests.map(q => catalog.query(q))));
}

run().catch(e => { console.error(e); process.exitCode = 1; });
