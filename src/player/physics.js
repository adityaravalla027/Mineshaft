/**
 * Discrete Java-style player movement reference model.
 * World units are blocks. Horizontal/vertical velocity is blocks per game tick.
 * The simulation advances at 20 ticks per second; render frame rate is irrelevant.
 * This is an explicitly documented approximation, not Mojang source code.
 */
export const PLAYER_PHYSICS = Object.freeze({
  TICK_RATE: 20,
  TICK_SECONDS: 1 / 20,
  WIDTH: 0.6,
  HEIGHT: 1.8,
  EYE_HEIGHT: 1.62,
  // Java stores this as a float; widen the float32 value into JS Number.
  STEP_HEIGHT: Math.fround(0.6),
  GROUND_FRICTION: 0.546,
  AIR_FRICTION: 0.91,
  WALK_ACCELERATION: 0.098,
  SPRINT_MULTIPLIER: 1.3,
  AIR_ACCELERATION: 0.02,
  GRAVITY_PER_TICK: 0.08,
  VERTICAL_DRAG: 0.98,
  JUMP_IMPULSE: 0.42,
  MAX_SUBSTEP: 0.2,
});


/** Return a frozen 3x3 sample grid over the player's foot footprint. */
export function getStepFootSamples(x, z, width = PLAYER_PHYSICS.WIDTH) {
  if (![x, z, width].every(Number.isFinite) || width <= 0) {
    throw new RangeError('step-foot sample coordinates and width must be finite; width must be positive');
  }
  const radius = Math.max(0, width / 2 - 1e-4);
  const offsets = [-radius, 0, radius];
  const points = [];
  for (const dz of offsets) for (const dx of offsets) points.push(Object.freeze([x + dx, z + dz]));
  return Object.freeze(points);
}

/**
 * Choose the highest real support surface that is within the player's automatic
 * step limit. Null means the obstacle must be handled as a collision.
 */
export function chooseStepUpSurface(currentFeetY, supportSurfaces, stepHeight = PLAYER_PHYSICS.STEP_HEIGHT) {
  if (!Number.isFinite(currentFeetY)) throw new TypeError('current feet Y must be finite');
  if (!Array.isArray(supportSurfaces)) throw new TypeError('supportSurfaces must be an array');
  if (!Number.isFinite(stepHeight) || stepHeight < 0) throw new RangeError('step height must be finite and non-negative');
  let candidate = null;
  const maxY = currentFeetY + stepHeight;
  for (const surface of supportSurfaces) {
    const y = typeof surface === 'number' ? surface : surface?.y;
    if (!Number.isFinite(y)) continue;
    if (y > currentFeetY + 1e-6 && y <= maxY + 1e-6) candidate = candidate === null ? y : Math.max(candidate, y);
  }
  return candidate;
}

export function horizontalAcceleration(inputX, inputZ, yaw, sprinting, grounded) {
  const length = Math.hypot(inputX, inputZ);
  if (length < 1e-8) return { x: 0, z: 0 };
  const ix = inputX / Math.max(1, length);
  const iz = inputZ / Math.max(1, length);
  const forwardX = -Math.sin(yaw);
  const forwardZ = -Math.cos(yaw);
  const rightX = Math.cos(yaw);
  const rightZ = -Math.sin(yaw);
  const magnitude = grounded
    ? PLAYER_PHYSICS.WALK_ACCELERATION * (sprinting ? PLAYER_PHYSICS.SPRINT_MULTIPLIER : 1)
    : PLAYER_PHYSICS.AIR_ACCELERATION;
  return {
    x: (forwardX * iz + rightX * ix) * magnitude,
    z: (forwardZ * iz + rightZ * ix) * magnitude,
  };
}

export function integrateHorizontal(vx, vz, ax, az, grounded) {
  const friction = grounded ? PLAYER_PHYSICS.GROUND_FRICTION : PLAYER_PHYSICS.AIR_FRICTION;
  // Java-style ordering: accelerate, move with the resulting velocity, then drag.
  const moveVx = vx + ax;
  const moveVz = vz + az;
  return { moveVx, moveVz, vx: moveVx * friction, vz: moveVz * friction };
}

export function integrateVertical(vy, grounded) {
  if (grounded && vy < 0) return 0;
  // Called after position integration: gravity then vertical drag for the next tick.
  return (vy - PLAYER_PHYSICS.GRAVITY_PER_TICK) * PLAYER_PHYSICS.VERTICAL_DRAG;
}

export function terminalHorizontalSpeed(acceleration = PLAYER_PHYSICS.WALK_ACCELERATION, friction = PLAYER_PHYSICS.GROUND_FRICTION) {
  return acceleration / (1 - friction) * PLAYER_PHYSICS.TICK_RATE;
}

/** Render-only interpolation; it never mutates authoritative simulation state. */
export function interpolateVector3Into(out, previous, current, alpha) {
  if (!out || !previous || !current) throw new TypeError('interpolation requires output, previous and current vectors');
  if (![out.x, out.y, out.z, previous.x, previous.y, previous.z, current.x, current.y, current.z, alpha].every(Number.isFinite)) {
    throw new TypeError('interpolation vectors and alpha must be finite');
  }
  const t = Math.max(0, Math.min(1, alpha));
  out.x = previous.x + (current.x - previous.x) * t;
  out.y = previous.y + (current.y - previous.y) * t;
  out.z = previous.z + (current.z - previous.z) * t;
  return out;
}