import test from 'node:test';
import assert from 'node:assert/strict';
import { TerrainGenerator } from '../src/world/generator.js';
import { BLOCKS, CONFIG } from '../src/core/config.js';

test('terrain generation is deterministic for a seed', () => {
  const a = new TerrainGenerator(123456), b = new TerrainGenerator(123456);
  for (const [x,z] of [[0,0],[12,-8],[-145,71],[300,220]]) {
    assert.equal(a.heightAt(x,z), b.heightAt(x,z));
    assert.equal(a.biomeAt(x,z), b.biomeAt(x,z));
    for (let y=0;y<CONFIG.WORLD_HEIGHT;y+=7) assert.equal(a.blockAt(x,y,z),b.blockAt(x,y,z));
  }
});

test('different seeds produce at least some different terrain', () => {
  const a = new TerrainGenerator(11), b = new TerrainGenerator(22);
  const samples = [[0,0],[15,15],[60,-30],[-80,120],[250,250]];
  assert.ok(samples.some(([x,z]) => a.heightAt(x,z) !== b.heightAt(x,z)));
});

test('generated heights stay within the world bounds', () => {
  const g = new TerrainGenerator(987654);
  for(let x=-300;x<=300;x+=17) for(let z=-300;z<=300;z+=19) {
    const h=g.heightAt(x,z);
    assert.ok(h>=5 && h<=CONFIG.WORLD_HEIGHT-10);
  }
});

test('block registry has stable unique ids and valid terrain blocks', () => {
  const ids=Object.values(BLOCKS).map(b=>b.id);
  assert.equal(new Set(ids).size,ids.length);
  const g=new TerrainGenerator(42);
  for(const [x,z] of [[0,0],[30,40],[-90,15]]) {
    for(let y=0;y<CONFIG.WORLD_HEIGHT;y++) assert.ok(BLOCKS.AIR.id===g.blockAt(x,y,z) || Object.values(BLOCKS).some(b=>b.id===g.blockAt(x,y,z)));
  }
});


test('survival movement and block reach use the Java-style baseline', async () => {
  const { CONFIG } = await import('../src/core/config.js');
  assert.equal(CONFIG.BLOCK_REACH, 4.5);
  const { terminalHorizontalSpeed, PLAYER_PHYSICS } = await import('../src/player/physics.js');
  assert.ok(Math.abs(terminalHorizontalSpeed() - 4.317) < 0.001);
  assert.ok(Math.abs(terminalHorizontalSpeed() * PLAYER_PHYSICS.SPRINT_MULTIPLIER - 5.612) < 0.001);
});