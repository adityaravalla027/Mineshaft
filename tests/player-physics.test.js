import test from 'node:test';
import assert from 'node:assert/strict';
import {
  PLAYER_PHYSICS,
  horizontalAcceleration,
  integrateHorizontal,
  integrateVertical,
  terminalHorizontalSpeed,
  interpolateVector3Into,
  chooseStepUpSurface,
  getStepFootSamples,
} from '../src/player/physics.js';

test('Java-style ground friction produces the documented walking terminal speed', () => {
  const speed = terminalHorizontalSpeed();
  assert.ok(Math.abs(speed - 4.3171806167) < 1e-6);
});

test('sprinting acceleration is exactly 30 percent above walking acceleration', () => {
  const walk = horizontalAcceleration(0, 1, 0, false, true);
  const sprint = horizontalAcceleration(0, 1, 0, true, true);
  assert.ok(Math.abs(sprint.z / walk.z - 1.3) < 1e-12);
});

test('diagonal input is normalized and does not exceed straight-line acceleration', () => {
  const straight = horizontalAcceleration(0, 1, 0, false, true);
  const diagonal = horizontalAcceleration(1, 1, 0, false, true);
  assert.ok(Math.abs(Math.hypot(diagonal.x, diagonal.z) - Math.hypot(straight.x, straight.z)) < 1e-12);
});

test('ground friction reduces horizontal velocity when there is no input', () => {
  const result = integrateHorizontal(0.2, 0, 0, 0, true);
  assert.ok(Math.abs(result.vx - 0.2 * PLAYER_PHYSICS.GROUND_FRICTION) < 1e-12);
});

test('air control is weaker than grounded control', () => {
  const ground = horizontalAcceleration(0, 1, 0, false, true);
  const air = horizontalAcceleration(0, 1, 0, false, false);
  assert.ok(Math.abs(air.z) < Math.abs(ground.z));
});

test('vertical integration applies gravity and drag, and grounded downward velocity is cancelled', () => {
  assert.ok(integrateVertical(0, false) < 0);
  assert.equal(integrateVertical(-0.2, true), 0);
});

test('jump impulse corresponds to Java-style 0.42 blocks per tick', () => {
  assert.equal(PLAYER_PHYSICS.JUMP_IMPULSE, 0.42);
});

test('render interpolation is linear, clamped, and does not mutate simulation vectors', () => {
  const previous = { x: 0, y: 10, z: -4 };
  const current = { x: 2, y: 12, z: 0 };
  const out = { x: 99, y: 99, z: 99 };
  assert.equal(interpolateVector3Into(out, previous, current, 0.25), out);
  assert.deepEqual(out, { x: 0.5, y: 10.5, z: -3 });
  assert.deepEqual(previous, { x: 0, y: 10, z: -4 });
  assert.deepEqual(current, { x: 2, y: 12, z: 0 });
  interpolateVector3Into(out, previous, current, 4);
  assert.deepEqual(out, current);
  assert.throws(() => interpolateVector3Into(out, previous, current, Number.NaN), /finite/);
});


test('Java-style step height widens the 32-bit float value', () => {
  assert.equal(PLAYER_PHYSICS.STEP_HEIGHT, Math.fround(0.6));
  assert.ok(PLAYER_PHYSICS.STEP_HEIGHT > 0.6);
});

test('step-up chooses the highest actual support within the configured rise limit', () => {
  const currentY = 10;
  assert.equal(chooseStepUpSurface(currentY, [{ y: 10 }, { y: 10.5 }, { y: 10.25 }]), 10.5);
  assert.equal(chooseStepUpSurface(currentY, [{ y: 10 }, { y: 11 }]), null, 'a full one-block obstacle is too high');
  assert.equal(chooseStepUpSurface(currentY, [{ y: 10.7 }]), null, 'a surface above the step limit is rejected');
  assert.equal(chooseStepUpSurface(currentY, [null, { y: NaN }, { y: 10.4 }]), 10.4);
});

test('step-up selection validates its mathematical inputs', () => {
  assert.throws(() => chooseStepUpSurface(NaN, []), /feet Y/);
  assert.throws(() => chooseStepUpSurface(0, null), /array/);
  assert.throws(() => chooseStepUpSurface(0, [], Infinity), /step height/);
});


test('step-up samples a bounded symmetric 3x3 grid over the player footprint', () => {
  const points = getStepFootSamples(5, -2);
  assert.equal(points.length, 9);
  assert.deepEqual(points[0], [5 - (PLAYER_PHYSICS.WIDTH / 2 - 1e-4), -2 - (PLAYER_PHYSICS.WIDTH / 2 - 1e-4)]);
  assert.deepEqual(points[4], [5, -2]);
  assert.deepEqual(points[8], [5 + (PLAYER_PHYSICS.WIDTH / 2 - 1e-4), -2 + (PLAYER_PHYSICS.WIDTH / 2 - 1e-4)]);
  assert.equal(Object.isFrozen(points), true);
  assert.ok(points.every(Object.isFrozen));
  assert.throws(() => getStepFootSamples(0, 0, 0), /width/);
});