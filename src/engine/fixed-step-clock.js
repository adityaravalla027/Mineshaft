/**
 * Authoritative fixed-step simulation clock.
 *
 * Gameplay advances in whole simulation ticks independent of render FPS.
 * Excess wall-clock time is deliberately discarded after a long stall so a
 * slow tab/device cannot enter an unbounded catch-up spiral.
 */
export class FixedStepClock {
  constructor({ stepSeconds = 1 / 20, maxFrameSeconds = 0.25, maxStepsPerFrame = 5 } = {}) {
    if (!Number.isFinite(stepSeconds) || stepSeconds <= 0) {
      throw new RangeError('stepSeconds must be positive and finite');
    }
    if (!Number.isFinite(maxFrameSeconds) || maxFrameSeconds < stepSeconds) {
      throw new RangeError('maxFrameSeconds must be finite and at least one simulation step');
    }
    if (!Number.isSafeInteger(maxStepsPerFrame) || maxStepsPerFrame < 1) {
      throw new RangeError('maxStepsPerFrame must be a positive integer');
    }
    this.stepSeconds = stepSeconds;
    this.maxFrameSeconds = maxFrameSeconds;
    this.maxStepsPerFrame = maxStepsPerFrame;
    this.accumulator = 0;
    this.tick = 0;
    this.totalDroppedSeconds = 0;
  }

  get alpha() {
    return Math.max(0, Math.min(1, this.accumulator / this.stepSeconds));
  }

  advance(frameSeconds, onStep) {
    if (!Number.isFinite(frameSeconds) || frameSeconds < 0) {
      throw new RangeError('frameSeconds must be finite and non-negative');
    }
    if (typeof onStep !== 'function') throw new TypeError('onStep must be a function');

    const accepted = Math.min(frameSeconds, this.maxFrameSeconds);
    let droppedThisFrame = frameSeconds - accepted;
    this.accumulator += accepted;
    let steps = 0;
    const epsilon = this.stepSeconds * 1e-10;

    while (this.accumulator + epsilon >= this.stepSeconds && steps < this.maxStepsPerFrame) {
      this.accumulator -= this.stepSeconds;
      if (this.accumulator < 0 && this.accumulator > -epsilon) this.accumulator = 0;
      this.tick += 1;
      steps += 1;
      onStep(this.stepSeconds, this.tick);
    }

    // If configured limits are lower than maxFrameSeconds, discard whole
    // excess ticks but retain the fractional remainder for interpolation.
    if (steps === this.maxStepsPerFrame && this.accumulator + epsilon >= this.stepSeconds) {
      const wholeSteps = Math.floor((this.accumulator + epsilon) / this.stepSeconds);
      const discarded = wholeSteps * this.stepSeconds;
      this.accumulator = Math.max(0, this.accumulator - discarded);
      droppedThisFrame += discarded;
    }

    if (Math.abs(this.accumulator) < epsilon) this.accumulator = 0;
    this.totalDroppedSeconds += droppedThisFrame;
    return Object.freeze({
      steps,
      tick: this.tick,
      alpha: this.alpha,
      droppedSeconds: droppedThisFrame,
      totalDroppedSeconds: this.totalDroppedSeconds,
    });
  }

  reset() {
    this.accumulator = 0;
    this.tick = 0;
    this.totalDroppedSeconds = 0;
  }
}