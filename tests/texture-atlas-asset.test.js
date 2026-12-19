import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';

const atlas = new URL('../public/textures/mineshaft-atlas.svg', import.meta.url);
const loader = new URL('../src/world/texture-atlas.js', import.meta.url);
const serviceWorker = new URL('../public/sw.js', import.meta.url);

test('Mineshaft atlas has one top, side and bottom tile for every current block ID', async () => {
  const svg = await readFile(atlas, 'utf8');
  const patterns = new Set([...svg.matchAll(/<pattern id="([^"]+)"/g)].map(match => match[1]));
  const cells = [...svg.matchAll(/<rect x="(\d+)" y="(\d+)" width="16" height="16" fill="url\(#([^)]*)\)"/g)];

  assert.match(svg, /width="128" height="160" viewBox="0 0 128 160"/);
  assert.equal(cells.length, 26 * 3, 'expected 78 atlas tiles');
  assert.equal(new Set(cells.map(match => `${match[1]},${match[2]}`)).size, 78, 'tile coordinates must be unique');
  for (const cell of cells) {
    assert.ok(patterns.has(cell[3]), `missing texture pattern: ${cell[3]}`);
    assert.ok(Number(cell[1]) % 16 === 0 && Number(cell[2]) % 16 === 0, 'tiles must align to the 16px grid');
  }
});

test('texture loader preserves the existing chunk-facing atlas contract', async () => {
  const source = await readFile(loader, 'utf8');
  assert.match(source, /export function createBlockAtlas\(\)/);
  assert.match(source, /tileUV\(blockId, face\)/);
  assert.match(source, /document\.createElement\('canvas'\)/);
  assert.match(source, /new THREE\.CanvasTexture\(canvas\)/);
  assert.match(source, /THREE\.NearestFilter/);
});

test('service worker precaches the atlas and caches later texture requests', async () => {
  const source = await readFile(serviceWorker, 'utf8');
  assert.match(source, /\.\/textures\/mineshaft-atlas\.svg/);
  assert.match(source, /url\.pathname\.startsWith\('\/textures\/'\)/);
  assert.match(source, /APP_VERSION = '0\.6\.24'/);
});
