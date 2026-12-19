import test from 'node:test';
import assert from 'node:assert/strict';
import { FixedStepClock } from '../src/engine/fixed-step-clock.js';
import { raycastVoxels } from '../src/engine/voxel-raycast.js';
import { TerrainGenerator } from '../src/world/generator.js';
import {
  PLAYER_PHYSICS,
  chooseStepUpSurface,
  horizontalAcceleration,
  integrateHorizontal,
  terminalHorizontalSpeed,
} from '../src/player/physics.js';
import { SurvivalSystem } from '../src/systems/survival.js';

test('fixed-step clock is independent of render frame partitioning', () => {
  const a = new FixedStepClock({ stepSeconds: 0.05, maxFrameSeconds: 1, maxStepsPerFrame: 20 });
  const b = new FixedStepClock({ stepSeconds: 0.05, maxFrameSeconds: 1, maxStepsPerFrame: 20 });
  let stepsA = 0, stepsB = 0;
  for (let i = 0; i < 10; i++) a.advance(0.05, () => stepsA++);
  for (let i = 0; i < 20; i++) b.advance(0.025, () => stepsB++);
  assert.equal(stepsA, 10);
  assert.equal(stepsB, 10);
  assert.equal(a.tick, b.tick);
});

test('fixed-step clock bounds catch-up after a long frame stall', () => {
  const clock = new FixedStepClock({ stepSeconds: 0.05, maxFrameSeconds: 0.25, maxStepsPerFrame: 5 });
  let count = 0;
  const result = clock.advance(5, () => count++);
  assert.equal(count, 5);
  assert.equal(result.steps, 5);
  assert.equal(result.droppedSeconds, 4.75);
  assert.equal(clock.totalDroppedSeconds, 4.75);
});

test('player movement input is normalized and preserves sprint multiplier', () => {
  const normal = horizontalAcceleration(1, 1, 0, false, true);
  const straight = horizontalAcceleration(0, 1, 0, false, true);
  assert.ok(Math.hypot(normal.x, normal.z) <= PLAYER_PHYSICS.WALK_ACCELERATION + 1e-12);
  assert.ok(Math.abs(Math.hypot(straight.x, straight.z) - PLAYER_PHYSICS.WALK_ACCELERATION) < 1e-12);
  const sprint = horizontalAcceleration(0, 1, 0, true, true);
  assert.ok(Math.abs(Math.hypot(sprint.x, sprint.z) - PLAYER_PHYSICS.WALK_ACCELERATION * PLAYER_PHYSICS.SPRINT_MULTIPLIER) < 1e-12);
});

test('ground movement terminal speed and friction ordering are stable', () => {
  assert.ok(Math.abs(terminalHorizontalSpeed() - 4.317180616740088) < 1e-10);
  const result = integrateHorizontal(1, 0, 0.1, 0, true);
  assert.equal(result.moveVx, 1.1);
  assert.equal(result.vx, 1.1 * PLAYER_PHYSICS.GROUND_FRICTION);
});

test('step-up selects the highest real surface within the configured limit only', () => {
  assert.equal(chooseStepUpSurface(10, [10.2, 10.6, 10.61, 9.8]), 10.6);
  assert.equal(chooseStepUpSurface(10, [10, 10.61, NaN]), null);
});

test('voxel DDA returns the nearest authoritative block cell and entered face', () => {
  const hit = raycastVoxels({
    origin: { x: 0.5, y: 0.5, z: 0.5 },
    direction: { x: 1, y: 0, z: 0 },
    maxDistance: 6,
    getBlock: (x, y, z) => x === 3 && y === 0 && z === 0 ? 7 : 0,
  });
  assert.equal(hit.x, 3);
  assert.equal(hit.y, 0);
  assert.equal(hit.z, 0);
  assert.equal(hit.id, 7);
  assert.equal(hit.normal.x, -1);
  assert.equal(hit.distance, 2.5);
});

test('voxel DDA skips fluids when targetability policy excludes them', () => {
  const hit = raycastVoxels({
    origin: { x: 0.5, y: 0.5, z: 0.5 },
    direction: { x: 1, y: 0, z: 0 },
    maxDistance: 6,
    getBlock: x => x === 2 ? 8 : x === 4 ? 3 : 0,
    isTargetable: id => id > 0 && id !== 8,
  });
  assert.equal(hit.id, 3);
  assert.equal(hit.x, 4);
});

test('seeded terrain is deterministic for height, biome and block generation', () => {
  const a = new TerrainGenerator(20261220);
  const b = new TerrainGenerator(20261220);
  for (const [x, z] of [[0, 0], [12, -7], [240, 83], [-91, -155]]) {
    assert.equal(a.heightAt(x, z), b.heightAt(x, z));
    assert.equal(a.biomeAt(x, z), b.biomeAt(x, z));
    const h = a.heightAt(x, z);
    assert.equal(a.blockAt(x, h, z), b.blockAt(x, h, z));
  }
});

test('survival hunger drains predictably and zero hunger causes periodic damage', () => {
  const system = new SurvivalSystem();
  const player = { food: 100, health: 100, position: { y: 12 }, grounded: false };
  system.update(18, player);
  assert.equal(player.food, 99);
  player.food = 0;
  system.update(5, player);
  assert.equal(player.health, 99);
});

test('survival defeat restores player to safe state and increments deaths', () => {
  const system = new SurvivalSystem();
  const safe = { x: 4, y: 20, z: 6 };
  const player = {
    health: 0, food: 0, position: { x: 0, y: 5, z: 0, copy(value) { this.x=value.x; this.y=value.y; this.z=value.z; } }, velocity: { set(x, y, z) { this.x=x;this.y=y;this.z=z; } },
    lastSafe: safe,
    resetRenderInterpolation() { this.reset = true; },
  };
  const message = system.update(0, player);
  assert.match(message, /defeated/i);
  assert.equal(system.deaths, 1);
  assert.equal(player.health, 75);
  assert.equal(player.food, 65);
  assert.deepEqual({ x: player.position.x, y: player.position.y, z: player.position.z }, safe);
  assert.equal(player.reset, true);
});
