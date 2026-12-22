#!/usr/bin/env node
// Compares bicycle profiles on real routes, on any Valhalla server.
//   node bench.mjs --url http://localhost:8012 --profiles before --group cols [--only Galibier] [--json out.json]
// The edges of each route are read back with trace_attributes, so that an unmodified server can be
// measured the same way as this one.
import fs from 'node:fs';
import { parseArgs } from 'node:util';

const { values: opt } = parseArgs({ options: {
  url: { type: 'string', default: 'http://localhost:8002' },
  profiles: { type: 'string', default: 'before' },
  group: { type: 'string', default: 'cols' },
  only: { type: 'string' }, kind: { type: 'string' }, json: { type: 'string' },
} });
const read = (f) => JSON.parse(fs.readFileSync(new URL(f, import.meta.url)));
const cases = Object.entries(read('cases.json')[opt.group]).filter(([n]) => !opt.only || n.includes(opt.only));
const profiles = Object.entries(read('profiles.json')[opt.profiles]).filter(([n]) => !opt.kind || n === opt.kind);
const TRAIL = new Set(['path', 'footway', 'steps', 'track', 'pedestrian', 'mountain_bike', 'bridleway', 'sidewalk']);

async function post(action, body) {
  const t = performance.now();
  const r = await fetch(`${opt.url}/${action}`, { method: 'POST', body: JSON.stringify(body) });
  const data = await r.json();
  if (!r.ok) throw new Error(`${action} ${r.status} ${data.error_code} ${data.error}`);
  return { data, ms: performance.now() - t };
}

async function measure(points, bicycle) {
  const locations = points.map(([lat, lon]) => ({ lat, lon }));
  const { data, ms } = await post('route', { locations, costing: 'bicycle', costing_options: { bicycle }, directions_type: 'none' });
  const { summary, legs } = data.trip;
  const row = { km: summary.length, h: summary.time / 3600, ms: Math.round(ms), trail: 0, unpaved: 0, big: 0, main: 0, ferry: 0 };
  // edge_walk is capped in length by the server: only the edges of short routes are read.
  if (summary.length < 190) {
    const { data: trace } = await post('trace_attributes', { encoded_polyline: legs[0].shape, shape_match: 'edge_walk',
      costing: 'bicycle', costing_options: { bicycle }, filters: { action: 'include', attributes: ['edge.length', 'edge.use', 'edge.unpaved', 'edge.road_class'] } });
    for (const e of trace.edges) {
      const m = e.length * 1000;
      if (TRAIL.has(e.use)) row.trail += m;
      if (e.unpaved) row.unpaved += m;
      if (e.use === 'ferry') row.ferry += m;
      if (['motorway', 'trunk', 'primary'].includes(e.road_class)) row.big += m;
      if (e.road_class === 'secondary') row.main += m;
    }
  } else row.trail = row.unpaved = row.big = row.main = row.ferry = NaN;
  return row;
}

const results = [];
for (const [profile, bicycle] of profiles) {
  console.log(`\n${profile.padEnd(28)}     km      h   trail m  unpaved m  primary km  secondary km  ferry m     ms`);
  const rows = await Promise.all(cases.map(async ([name, points]) => {
    try { return { name, ...(await measure(points, bicycle)) }; } catch (e) { return { name, error: e.message }; }
  }));
  const num = (v, w, d = 0) => (Number.isNaN(v) ? '-' : v.toFixed(d)).padStart(w);
  for (const r of rows) {
    results.push({ profile, ...r });
    console.log(r.error ? `${r.name.padEnd(28)} ${r.error}`
      : `${r.name.padEnd(28)}${num(r.km, 7, 1)}${num(r.h, 7, 1)}${num(r.trail, 10)}${num(r.unpaved, 11)}${num(r.big / 1000, 12, 1)}${num(r.main / 1000, 14, 1)}${num(r.ferry, 9)}${num(r.ms, 7)}`);
  }
}
if (opt.json) fs.writeFileSync(opt.json, JSON.stringify(results, null, 1));
