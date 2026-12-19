
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { BLOCKS } from '../src/core/config.js';

const blockAtlasUrl = new URL('../public/textures/mineshaft-atlas.svg', import.meta.url);
const itemAtlasUrl = new URL('../public/textures/items.svg', import.meta.url);
const catalogUrl = new URL('../public/textures/texture-pack.json', import.meta.url);
const loaderUrl = new URL('../src/world/texture-atlas.js', import.meta.url);
const hudUrl = new URL('../src/ui/hud.js', import.meta.url);
const cssUrl = new URL('../src/style.css', import.meta.url);
const serviceWorkerUrl = new URL('../public/sw.js', import.meta.url);

test('block texture atlas contains top, side and bottom tiles for every registered block', async () => {
  const [svg, catalog] = await Promise.all([
    readFile(blockAtlasUrl, 'utf8'),
    readFile(catalogUrl, 'utf8').then(JSON.parse),
  ]);
  const cells = [...svg.matchAll(/<g id="block-(\d+)-(top|side|bottom)" data-block-id="(\d+)" data-face="(top|side|bottom)"/g)];
  const expectedBlocks = Object.values(BLOCKS).filter(block => block.id > 0).sort((a,b) => a.id-b.id);
  assert.match(svg, /width="128" height="160" viewBox="0 0 128 160"/);
  assert.equal(cells.length, expectedBlocks.length * 3, 'every block must have three directional faces');
  assert.equal(new Set(cells.map(m => m[0])).size, cells.length, 'all tile IDs must be unique');
  assert.equal(catalog.blocks.entries.length, expectedBlocks.length);
  for (const block of expectedBlocks) {
    const entry = catalog.blocks.entries.find(value => value.id === block.id);
    assert.ok(entry, `catalog missing block ${block.id} (${block.name})`);
    for (const face of ['top','side','bottom']) {
      const match = cells.find(m => Number(m[1]) === block.id && m[2] === face);
      assert.ok(match, `atlas missing ${block.name} ${face} face`);
      assert.equal(Number(match[3]), block.id);
      assert.equal(match[4], face);
      const faceIndex = ['top','side','bottom'].indexOf(face);
      assert.deepEqual(entry.faces[face], [((block.id-1)*3+faceIndex)%8, Math.floor(((block.id-1)*3+faceIndex)/8)]);
    }
  }
});

test('item sprite atlas covers every item in its catalog and every icon is placed once', async () => {
  const [svg, catalog] = await Promise.all([
    readFile(itemAtlasUrl, 'utf8'),
    readFile(catalogUrl, 'utf8').then(JSON.parse),
  ]);
  const cells = [...svg.matchAll(/<g id="item-([A-Z0-9_]+)" data-item="([A-Z0-9_]+)"/g)];
  const keys = Object.keys(catalog.items.entries);
  assert.equal(cells.length, keys.length);
  assert.equal(keys.length, 41);
  assert.equal(new Set(cells.map(m => m[1])).size, keys.length);
  for (const key of keys) assert.ok(cells.some(m => m[1] === key && m[2] === key), `missing item icon ${key}`);
});

test('HUD selects the item atlas and CSS maps every catalog icon', async () => {
  const [hud, css, catalog] = await Promise.all([
    readFile(hudUrl, 'utf8'),
    readFile(cssUrl, 'utf8'),
    readFile(catalogUrl, 'utf8').then(JSON.parse),
  ]);
  assert.match(hud, /class="item-icon\$\{slot\.count>0\?'':' empty'\}" data-icon="\$\{slot\.count>0\?slot\.key:''\}"/);
  assert.match(hud, /class="item-icon" data-icon="\$\{item\.key\}"/);
  assert.match(css, /background-image:url\('\/textures\/items\.svg'\)/);
  for (const key of Object.keys(catalog.items.entries)) assert.ok(css.includes(`data-icon="${key}"`), `CSS missing item position ${key}`);
});

test('runtime texture loader preserves chunk tile UV contract', async () => {
  const source = await readFile(loaderUrl, 'utf8');
  assert.match(source, /export function createBlockAtlas\(\)/);
  assert.match(source, /tileUV\(blockId, face\)/);
  assert.match(source, /new THREE\.TextureLoader\(\)\.load/);
  assert.match(source, /textures\/mineshaft-atlas\.svg/);
  assert.match(source, /THREE\.NearestFilter/);
});

test('service worker precaches and caches the complete texture pack offline', async () => {
  const source = await readFile(serviceWorkerUrl, 'utf8');
  assert.match(source, /APP_VERSION = '0\.6\.26'/);
  assert.match(source, /\.\/textures\/mineshaft-atlas\.svg/);
  assert.match(source, /\.\/textures\/items\.svg/);
  assert.match(source, /\.\/textures\/texture-pack\.json/);
  assert.match(source, /url\.pathname\.startsWith\('\/textures\/'\)/);
});
