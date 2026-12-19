import test from 'node:test';
import assert from 'node:assert/strict';
import { SurvivalSystem } from '../src/systems/survival.js';

function vector(x = 0, y = 0, z = 0) {
  return { x, y, z, copy(other) { this.x = other.x; this.y = other.y; this.z = other.z; return this; }, set(nx, ny, nz) { this.x = nx; this.y = ny; this.z = nz; return this; } };
}
function playerState({ y = 10, safeY = 10, health = 100, food = 100, grounded = false } = {}) {
  let interpolationResets = 0;
  const player = {
    position: vector(0, y, 0), lastSafe: vector(0, safeY, 0), velocity: vector(),
    health, food, grounded, jumpRequested: false,
    resetRenderInterpolation() { interpolationResets++; },
    get interpolationResets() { return interpolationResets; },
  };
  return player;
}

test('fall damage begins after three blocks and applies floor(distance - 3)', () => {
  const survival = new SurvivalSystem();
  const player = playerState({ y: 6, safeY: 6, grounded: true });
  survival.lastY = 10;
  survival.update(0.05, player);
  assert.equal(player.health, 99); // Four blocks fallen: floor(4 - 3) = 1.
  assert.equal(survival.fallDistance, 0);
});

test('falls of three blocks or less do not cause damage', () => {
  const survival = new SurvivalSystem();
  const player = playerState({ y: 7, safeY: 7, grounded: true });
  survival.lastY = 10;
  survival.update(0.05, player);
  assert.equal(player.health, 100);
  assert.equal(survival.fallDistance, 0);
});

test('respawn resets fall tracking, physics interpolation and jump state', () => {
  const survival = new SurvivalSystem();
  const player = playerState({ y: 35, safeY: 5, health: 0, food: 20, grounded: true });
  player.jumpRequested = true;
  player.velocity.set(2, -3, 4);
  survival.lastY = 40;
  survival.fallDistance = 8;
  const message = survival.update(0.05, player);
  assert.match(message, /defeated/);
  assert.deepEqual([player.position.x, player.position.y, player.position.z], [0, 5, 0]);
  assert.deepEqual([player.velocity.x, player.velocity.y, player.velocity.z], [0, 0, 0]);
  assert.equal(player.health, 75);
  assert.equal(player.food, 65);
  assert.equal(player.grounded, false);
  assert.equal(player.jumpRequested, false);
  assert.equal(player.interpolationResets, 1);
  assert.equal(survival.lastY, 5);
  assert.equal(survival.fallDistance, 0);
});

test('respawn does not create phantom fall distance on the following tick', () => {
  const survival = new SurvivalSystem();
  const player = playerState({ y: 35, safeY: 5, health: 0 });
  survival.lastY = 40;
  survival.update(0.05, player);
  player.position.y = 4.9;
  survival.update(0.05, player);
  assert.ok(survival.fallDistance < 0.11);
});