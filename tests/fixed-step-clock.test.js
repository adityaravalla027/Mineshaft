import test from 'node:test';
import assert from 'node:assert/strict';
import { FixedStepClock } from '../src/engine/fixed-step-clock.js';

function runFrames(frameCount, frameSeconds) {
  const clock = new FixedStepClock();
  const ticks = [];
  for (let index = 0; index < frameCount; index++) {
    clock.advance(frameSeconds, (_step, tick) => ticks.push(tick));
  }
  return { clock, ticks };
}

test('simulation tick count is independent of 30, 60 and 144 FPS rendering', () => {
  const at30 = runFrames(30, 1 / 30);
  const at60 = runFrames(60, 1 / 60);
  const at144 = runFrames(144, 1 / 144);
  assert.equal(at30.clock.tick, 20);
  assert.equal(at60.clock.tick, 20);
  assert.equal(at144.clock.tick, 20);
  assert.deepEqual(at30.ticks, at60.ticks);
  assert.deepEqual(at60.ticks, at144.ticks);
  assert.ok(Math.abs(at30.clock.alpha) < 1e-8);
  assert.ok(Math.abs(at60.clock.alpha) < 1e-8);
  assert.ok(Math.abs(at144.clock.alpha) < 1e-8);
});

test('clock reports whole ticks and a render interpolation remainder', () => {
  const clock = new FixedStepClock();
  const result = clock.advance(0.075, () => {});
  assert.equal(result.steps, 1);
  assert.equal(result.tick, 1);
  assert.ok(Math.abs(result.alpha - 0.5) < 1e-9);
});

test('long frame stalls discard excess wall time instead of causing a catch-up spiral', () => {
  const clock = new FixedStepClock();
  let callbacks = 0;
  const result = clock.advance(1, () => callbacks++);
  assert.equal(callbacks, 5);
  assert.equal(result.steps, 5);
  assert.ok(Math.abs(result.droppedSeconds - 0.75) < 1e-9);
  assert.ok(Math.abs(result.totalDroppedSeconds - 0.75) < 1e-9);
  assert.equal(result.alpha, 0);
});

test('clock enforces the configured maximum number of steps per frame', () => {
  const clock = new FixedStepClock({ maxFrameSeconds: 0.5, maxStepsPerFrame: 4 });
  const result = clock.advance(0.5, () => {});
  assert.equal(result.steps, 4);
  assert.ok(Math.abs(result.droppedSeconds - 0.3) < 1e-9);
  assert.equal(result.alpha, 0);
});

test('clock rejects invalid deltas, callbacks and constructor options', () => {
  const clock = new FixedStepClock();
  assert.throws(() => clock.advance(-0.1, () => {}), /finite and non-negative/);
  assert.throws(() => clock.advance(0.1, null), /onStep/);
  assert.throws(() => new FixedStepClock({ stepSeconds: 0 }), /stepSeconds/);
  assert.throws(() => new FixedStepClock({ maxFrameSeconds: 0.001 }), /at least one simulation step/);
  assert.throws(() => new FixedStepClock({ maxStepsPerFrame: 0 }), /positive integer/);
});

test('reset clears accumulator, tick count and dropped-time accounting', () => {
  const clock = new FixedStepClock();
  clock.advance(1, () => {});
  clock.reset();
  assert.equal(clock.tick, 0);
  assert.equal(clock.alpha, 0);
  assert.equal(clock.totalDroppedSeconds, 0);
});