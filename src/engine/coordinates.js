/**
 * MAATI's canonical world-coordinate contract.
 *
 * Units: one world unit is one full block.
 * Axes: +X east, +Y up, -Z forward/north (camera yaw zero looks toward -Z).
 * Block addressing: integer (x, y, z) identifies the block occupying
 * [x,x+1) x [y,y+1) x [z,z+1).
 * Chunk addressing: floor division is required, including for negative X/Z.
 *
 * Keep these conversions at the engine boundary. Do not scatter coordinate
 * transforms through gameplay, inventory, UI, or persistence modules.
 */
export const WORLD_COORDINATE_CONTRACT = Object.freeze({
  units: 'blocks',
  axisX: 'east-positive',
  axisY: 'up-positive',
  axisZ: 'south-positive',
  forwardAtYawZero: '-Z',
  blockCell: 'integer-coordinate-is-lower-corner',
  chunkDivision: 'mathematical-floor',
});

function finite(value, label) {
  if (!Number.isFinite(value)) throw new TypeError(`${label} must be a finite number`);
  return value;
}

export function blockCoordinate(value, label = 'coordinate') {
  return Math.floor(finite(value, label));
}

export function blockPosition(x, y, z) {
  return Object.freeze({
    x: blockCoordinate(x, 'x'),
    y: blockCoordinate(y, 'y'),
    z: blockCoordinate(z, 'z'),
  });
}

export function chunkCoordinate(value, chunkSize) {
  finite(value, 'world coordinate');
  if (!Number.isInteger(chunkSize) || chunkSize <= 0) {
    throw new RangeError('chunkSize must be a positive integer');
  }
  return Math.floor(value / chunkSize);
}

export function chunkPosition(x, z, chunkSize) {
  return Object.freeze({
    x: chunkCoordinate(x, chunkSize),
    z: chunkCoordinate(z, chunkSize),
  });
}