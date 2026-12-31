'use strict';
const $ = id => document.getElementById(id);
const canvas = $('map'), ctx = canvas.getContext('2d');
const Jan = Date.UTC(2024, 0, 1), hour = 3600000;
const degree = Math.PI / 180;
let lon = 121.56, lat = 24, hours = 720, land, points, answer, revision = 0;
const fmt = value => value.toLocaleString('en-US');
const timestamp = ms => new Date(+ms).toISOString().slice(5, 16).replace('T', ' ');
const wrap = x => ((x + 180) % 360 + 360) % 360 - 180;
const params = () => ({lon, lat, from: Jan + Number($('start').value) * hour, hours,
  min: Number($('mag').value), km: Number($('radius').value)});

let catalog;

function draw() {
  if (!points || !answer) return;
  const p = params();
  const scale = window.devicePixelRatio || 1;
  const width = canvas.clientWidth;
  canvas.width = Math.round(width * scale);
  canvas.height = Math.round(width * scale / 2);
  const unit = width / 360;
  const middle = 150;
  const xy = (x, y) => [(wrap(x - middle) + 180) * unit, (90 - y) * unit];
  ctx.setTransform(scale, 0, 0, scale, 0, 0);

  function shape(ring, closed, shift = 0) {
    let last;
    ring.forEach(([lon, lat], i) => {
      let [x, y] = xy(lon, lat);
      // Natural Earth polygons already split at 180°. Preserve the Antarctic
      // closing edge along latitude -90 instead of wrapping it to zero length.
      if (closed) x = (lon - middle + 180) * unit;
      else if (i) {
        while (x - last > width / 2) x -= width;
        while (x - last < -width / 2) x += width;
      }
      last = x;
      if (i === 0) ctx.moveTo(x + shift, y);
      else ctx.lineTo(x + shift, y);
    });
    if (closed) ctx.closePath();
  }
  ctx.lineWidth = 0.7;
  ctx.strokeStyle = '#3b5d62';
  ctx.fillStyle = '#24454b';
  for (const poly of land) {
    ctx.beginPath();
    for (const ring of poly) for (const shift of [-width, 0, width]) shape(ring, true, shift);
    ctx.fill('evenodd');
    ctx.stroke();
  }
  ctx.strokeStyle = '#8eb0ae33';
  ctx.beginPath();
  for (let x = 0; x <= 360; x += 30) {
    ctx.moveTo(x*unit, 0);
    ctx.lineTo(x*unit, 180*unit);
    if (x <= 180) {
      ctx.moveTo(0, x*unit);
      ctx.lineTo(width, x*unit);
    }
  }
  ctx.stroke();
  const dot = (x, y, r, color) => {
    ctx.fillStyle = color;
    ctx.beginPath();
    ctx.arc(x, y, r, 0, 2*Math.PI);
    ctx.fill();
  };
  const selected = [];
  ctx.fillStyle = '#7fa2a445';
  for (const [x, y, t, m] of points) {
    const pos = xy(x, y);
    ctx.fillRect(pos[0]-0.6, pos[1]-0.6, 1.2, 1.2);
    if (t >= p.from && t < p.from + hours * hour && m >= p.min) selected.push([...pos, m]);
  }
  for (const [x, y, m] of selected) dot(x, y, Math.max(1.1, (m-1.5)*0.65), '#64ebd4ba');
  $('filter').textContent = fmt(selected.length) + ' match time and magnitude worldwide.';

  // Sample a small circle on the sphere, then unwrap longitudes across the map seam.
  const circle = [];
  const r = p.km / 6371.0088, phi = lat * degree;
  for (let i = 0; i <= 240; i++) {
    const b = i * 2 * Math.PI / 240;
    // Rotate the unit vector in a local north/east frame. Unlike the usual
    // longitude formula this remains well-defined when the center is a pole.
    const sinY = Math.sin(phi)*Math.cos(r) + Math.cos(phi)*Math.sin(r)*Math.cos(b);
    const y = Math.asin(Math.max(-1, Math.min(1, sinY)));
    const dx = Math.atan2(Math.sin(b)*Math.sin(r),
                          Math.cos(phi)*Math.cos(r)-Math.sin(phi)*Math.sin(r)*Math.cos(b));
    circle.push([lon + dx/degree, y/degree]);
  }
  ctx.strokeStyle = '#ffbe73';
  ctx.lineWidth = 1.4;
  ctx.setLineDash([4, 3]);
  ctx.beginPath();
  for (const shift of [-width, 0, width]) shape(circle, false, shift);
  ctx.stroke();
  ctx.setLineDash([]);
  for (const e of answer.nearest.hits) {
    const [x,y] = xy(e.lon, e.lat);
    dot(x,y,4.4,'#0f282e');
    dot(x,y,3.2,'#ffac58');
  }
  const [x,y] = xy(lon, lat);
  ctx.beginPath();
  ctx.strokeStyle = '#fff';
  ctx.arc(x, y, 8, 0, 2*Math.PI);
  ctx.moveTo(x-13,y); ctx.lineTo(x+13,y);
  ctx.moveTo(x,y-13); ctx.lineTo(x,y+13);
  ctx.stroke();
}

function render() {
  const {nearest, circle, rows} = answer;
  const w = nearest.work;
  const share = (100 * nearest.eligible_by_time / rows).toFixed(nearest.eligible_by_time < 20 ? 3 : 1);
  $('status').textContent = fmt(rows) + ' events  /  ' + catalog.engine + ' index ready';
  $('coords').textContent = Math.abs(lat).toFixed(2) + '°' + (lat < 0 ? 'S' : 'N') + '   ' +
      Math.abs(lon).toFixed(2) + '°' + (lon < 0 ? 'W' : 'E');
  $('within').textContent = fmt(circle.matches);
  $('plan').textContent = nearest.plan;
  const reasons = {
    time_slice: 'At most 512 rows fall in the time window. Read those rows directly.',
    hybrid: 'The window covers less than a quarter of the catalog. Split by time and space.',
    spatial: 'At least a quarter of the catalog is in range. Use the spatial tree.'
  };
  $('why').textContent = fmt(nearest.eligible_by_time) + ' rows (' + share + '%) before magnitude filtering. ' + reasons[nearest.plan];
  [w.filtered, w.outside, w.inspected].forEach((n, i) => {
    document.querySelectorAll('.stack i')[i].style.flexGrow = String(n);
    $(['filtered', 'outside', 'read'][i]).textContent = fmt(n);
  });
  $('work').textContent = fmt(w.distances) + ' point distances evaluated for the nearest 5. The radius applies only to the circle count.';
  $('events').replaceChildren();
  for (const hit of nearest.hits) {
    const tr = $('events').insertRow();
    const link = document.createElement('a');
    link.href = 'https://earthquake.usgs.gov/earthquakes/eventpage/' + encodeURIComponent(hit.source);
    link.textContent = hit.source;
    link.target = '_blank';
    link.rel = 'noopener noreferrer';
    tr.insertCell().append(link);
    for (const v of [timestamp(hit.time_ms), hit.value.toFixed(1), hit.km.toFixed(1)]) tr.insertCell().textContent = v;
  }
  if (!nearest.hits.length) {
    const td = $('events').insertRow().insertCell();
    td.colSpan = 4;
    td.textContent = 'No matching events. Widen the time or magnitude filter.';
  }
  draw();
}

async function update() {
  const current = ++revision;
  $('start').max = String(8784 - hours);
  if (+$('start').value > +$('start').max) $('start').value = $('start').max;
  $('start').disabled = hours === 8784;
  const q = params();
  $('date').textContent = timestamp(q.from);
  $('threshold').textContent = q.min.toFixed(1);
  $('distance').textContent = fmt(q.km) + ' km';
  try {
    const result = await catalog.query(q);
    if (current === revision) { answer = result; render(); }
  } catch (error) {
    $('status').textContent = error.message;
  }
}

function bind() {
  for (const btn of $('windows').children) btn.onclick = () => {
    for (const b of $('windows').children) b.setAttribute('aria-pressed', String(b === btn));
    hours = Number(btn.dataset.hours);
    update();
  };
  for (const btn of $('presets').children) btn.onclick = () => {
    lon = +btn.dataset.x; lat = +btn.dataset.y;
    update();
  };
  for (const slider of document.querySelectorAll('input')) slider.oninput = update;
  canvas.onclick = e => {
    const box = canvas.getBoundingClientRect();
    lon = wrap(150 + 360 * ((e.clientX-box.left)/box.width - 0.5));
    lat = Math.max(-90, Math.min(90, 90 - 180 * (e.clientY-box.top) / box.height));
    update();
  };
  canvas.onkeydown = e => {
    if (!['ArrowRight', 'ArrowLeft', 'ArrowUp', 'ArrowDown'].includes(e.key)) return;
    e.preventDefault();
    lon = wrap(lon + (e.key==='ArrowRight') - (e.key==='ArrowLeft'));
    lat = Math.max(-90, Math.min(90, lat + (e.key==='ArrowUp') - (e.key==='ArrowDown')));
    update();
  };
  window.onresize = draw;
}

openCatalog().then(source => {
  catalog = source;
  ({land, points} = source);
  bind();
  update();
}).catch(e => { $('status').textContent = e.message; });
