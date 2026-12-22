#!/usr/bin/env node
// Checks known hard routes of the Alps against the limits of checks.json. Exits with 1 when one is off.
//   node check.mjs --url http://localhost:8012 [--only Flüelen]
import fs from 'node:fs';
import { parseArgs } from 'node:util';

const { values: opt } = parseArgs({ options: {
  url: { type: 'string', default: 'http://localhost:8002' }, only: { type: 'string' },
} });
const read = (f) => JSON.parse(fs.readFileSync(new URL(f, import.meta.url)));
const profiles = read('profiles.json').after;
const TRAIL = new Set(['path', 'footway', 'steps', 'pedestrian', 'mountain_bike', 'bridleway', 'sidewalk']);

async function measure({ points, bicycle, zones, radius }, profile) {
  const t = performance.now();
  const r = await fetch(`${opt.url}/route`, { method: 'POST', body: JSON.stringify({
    locations: points.map(([lat, lon]) => ({ lat, lon, ...(radius && { radius }) })), zones,
    costing: 'bicycle', costing_options: { bicycle: { ...profiles[profile], ...bicycle } },
    edge_attributes: true, directions_type: 'none' }) });
  const { trip, error } = await r.json();
  if (!trip) throw new Error(error);
  const edges = trip.legs.flatMap((l) => l.edges);
  const sum = (test) => edges.reduce((km, e) => km + (test(e) ? e.length : 0), 0);
  return { km: trip.summary.length, trail: sum((e) => TRAIL.has(e.use)), steps: sum((e) => e.use === 'steps'),
    ferry: sum((e) => e.use === 'ferry'), seconds: (performance.now() - t) / 1000 };
}

let failed = 0;
for (const check of read('checks.json')) {
  if (opt.only && !check.name.includes(opt.only)) continue;
  for (const [profile, limits] of Object.entries(check.expect)) {
    let got, off;
    try {
      got = await measure(check, profile);
      off = Object.entries(limits).filter(([k, [min, max]]) => got[k] < min || got[k] > max).map(([k, l]) => `${k} not in ${l.join('-')}`);
    } catch (e) { off = [e.message]; }
    if (off.length) failed++;
    console.log(`${off.length ? 'FAIL' : 'ok  '} ${check.name} (${profile}) ${got ? Object.entries(got).map(([k, v]) => `${k} ${v.toFixed(2)}`).join('  ') : ''} ${off.join(', ')}`);
  }
}
process.exitCode = failed ? 1 : 0;
