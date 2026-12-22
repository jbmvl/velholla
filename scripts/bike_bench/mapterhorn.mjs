// Download the Mapterhorn tiles of a box: node mapterhorn.mjs <dir> <zoom> <west,south,east,north>
// A tile the dataset does not have (404) is listed in <dir>/<zoom>.missing, not retried.
import { mkdir, writeFile, access, appendFile, rename } from 'node:fs/promises';

const [dir, zoom, box] = process.argv.slice(2);
const z = Number(zoom), n = 2 ** z;
const [w, s, e, north] = box.split(',').map(Number);
const tx = (lng) => Math.floor(((lng + 180) / 360) * n);
const ty = (lat) => Math.floor((0.5 - Math.asinh(Math.tan((lat * Math.PI) / 180)) / (2 * Math.PI)) * n);
const queue = [];
for (let x = tx(w); x <= tx(e); x++) for (let y = ty(north); y <= ty(s); y++) queue.push([x, y]);
const total = queue.length;
let done = 0, missing = 0, failed = 0;

async function fetchTile(x, y) {
  const path = `${dir}/${z}/${x}/${y}.webp`;
  if (await access(path).then(() => true, () => false)) return;
  for (let attempt = 0; ; attempt++) {
    try {
      const res = await fetch(`https://tiles.mapterhorn.com/${z}/${x}/${y}.webp`);
      if (res.status === 404) { missing++; await appendFile(`${dir}/${z}.missing`, `${x}/${y}\n`); return; }
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      const body = Buffer.from(await res.arrayBuffer());
      await mkdir(`${dir}/${z}/${x}`, { recursive: true });
      await writeFile(`${path}.part`, body);
      await rename(`${path}.part`, path);
      return;
    } catch (err) {
      if (attempt === 4) { failed++; console.error(`${x}/${y}: ${err.message}`); return; }
      await new Promise((r) => setTimeout(r, 1000 * 2 ** attempt));
    }
  }
}
await mkdir(dir, { recursive: true });
await Promise.all(Array.from({ length: 6 }, async () => {
  for (let t; (t = queue.pop()); ) { await fetchTile(...t); done++; }
}));
console.log(JSON.stringify({ z, total, done, missing, failed }));
process.exitCode = failed ? 1 : 0;
