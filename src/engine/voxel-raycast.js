const AXES = Object.freeze(['x', 'y', 'z']);
const TIE_EPSILON = 1e-10;
const HIT_EPSILON = 1e-9;
const FULL_CUBE = Object.freeze([
  Object.freeze({ minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 1, maxZ: 1 }),
]);

function finiteVector(value) {
  return value && Number.isFinite(value.x) && Number.isFinite(value.y) && Number.isFinite(value.z);
}

function dominantAxis(direction) {
  let axis = 0;
  if (Math.abs(direction.y) > Math.abs(direction.x)) axis = 1;
  if (Math.abs(direction.z) > Math.abs(direction[AXES[axis]])) axis = 2;
  return axis;
}

function intersectShapes(origin, direction, cell, shapes, entryDistance, exitDistance, maxDistance) {
  let best = null;
  for (const shape of shapes) {
    if (!shape || ![shape.minX, shape.minY, shape.minZ, shape.maxX, shape.maxY, shape.maxZ].every(Number.isFinite)
      || shape.minX < 0 || shape.minY < 0 || shape.minZ < 0
      || shape.maxX > 1 || shape.maxY > 1 || shape.maxZ > 1
      || shape.minX >= shape.maxX || shape.minY >= shape.maxY || shape.minZ >= shape.maxZ) {
      throw new TypeError('selection shapes must be non-empty block-local AABBs with valid bounds');
    }

    const mins = [cell[0] + shape.minX, cell[1] + shape.minY, cell[2] + shape.minZ];
    const maxs = [cell[0] + shape.maxX, cell[1] + shape.maxY, cell[2] + shape.maxZ];
    const origins = [origin.x, origin.y, origin.z];
    const directions = [direction.x, direction.y, direction.z];
    let near = -Infinity;
    let far = Infinity;
    let nearAxis = -1;
    let nearSign = 0;
    let misses = false;

    for (let axis = 0; axis < 3; axis++) {
      const d = directions[axis], o = origins[axis];
      if (d === 0) {
        if (o < mins[axis] - HIT_EPSILON || o > maxs[axis] + HIT_EPSILON) {
          misses = true;
          break;
        }
        continue;
      }
      const first = (mins[axis] - o) / d;
      const second = (maxs[axis] - o) / d;
      const axisNear = Math.min(first, second);
      const axisFar = Math.max(first, second);
      const axisNearSign = d > 0 ? -1 : 1;
      if (axisNear > near + TIE_EPSILON) {
        near = axisNear;
        nearAxis = axis;
        nearSign = axisNearSign;
      }
      far = Math.min(far, axisFar);
      if (near > far + TIE_EPSILON) {
        misses = true;
        break;
      }
    }
    if (misses || far < -HIT_EPSILON) continue;

    const distance = Math.max(0, near);
    if (distance + HIT_EPSILON < entryDistance
      || distance > exitDistance + HIT_EPSILON
      || distance > maxDistance + HIT_EPSILON) continue;

    if (near < 0 || nearAxis < 0) {
      nearAxis = dominantAxis(direction);
      nearSign = direction[AXES[nearAxis]] > 0 ? -1 : 1;
    }
    if (!best || distance < best.distance) best = { distance, normalAxis: nearAxis, normalSign: nearSign };
  }
  return best;
}

/**
 * Traverse the voxel grid with Amanatides–Woo DDA and intersect the explicit
 * selection AABBs inside each visited cell. Coordinates/reach use block units.
 * Block IDs always come from the caller's authoritative world-data function.
 */
export function raycastVoxels({
  origin, direction, maxDistance, getBlock,
  isTargetable = id => id > 0,
  getSelectionShapes = () => FULL_CUBE,
}) {
  if (!finiteVector(origin) || !finiteVector(direction)) throw new TypeError('voxel raycast requires finite origin and direction vectors');
  if (!Number.isFinite(maxDistance) || maxDistance < 0) throw new RangeError('maxDistance must be a non-negative finite block distance');
  if (typeof getBlock !== 'function') throw new TypeError('voxel raycast requires getBlock(x,y,z)');
  if (typeof isTargetable !== 'function') throw new TypeError('isTargetable must be a function');
  if (typeof getSelectionShapes !== 'function') throw new TypeError('getSelectionShapes must be a function');

  const length = Math.hypot(direction.x, direction.y, direction.z);
  if (!Number.isFinite(length) || length === 0) throw new RangeError('voxel raycast direction must have a finite non-zero magnitude');
  const unit = { x: direction.x / length, y: direction.y / length, z: direction.z / length };
  const components = [unit.x, unit.y, unit.z];
  const originComponents = [origin.x, origin.y, origin.z];
  const steps = components.map(value => value > 0 ? 1 : value < 0 ? -1 : 0);
  const cells = originComponents.map((value, axis) => {
    const cell = Math.floor(value);
    if (!Number.isSafeInteger(cell)) throw new RangeError('voxel raycast origin must map to safe integer block coordinates');
    // At an exact grid plane a negative ray begins in the cell it enters.
    const initialCell = steps[axis] < 0 && value === cell ? cell - 1 : cell;
    if (!Number.isSafeInteger(initialCell)) throw new RangeError('voxel raycast origin must map to safe integer block coordinates');
    return initialCell;
  });
  const deltas = components.map(value => value === 0 ? Infinity : Math.abs(1 / value));
  const maxima = components.map((value, axis) => {
    const step = steps[axis], cell = cells[axis], position = originComponents[axis];
    if (step > 0) return (cell + 1 - position) / value;
    if (step < 0) return (position - cell) / -value;
    return Infinity;
  });

  const makeHit = (id, distance, normalAxis, normalSign) => {
    const normal = { x: 0, y: 0, z: 0 };
    normal[AXES[normalAxis]] = normalSign;
    return Object.freeze({
      x: cells[0], y: cells[1], z: cells[2], id,
      normal: Object.freeze(normal),
      point: Object.freeze({
        x: origin.x + unit.x * distance,
        y: origin.y + unit.y * distance,
        z: origin.z + unit.z * distance,
      }),
      distance,
    });
  };

  let entryDistance = 0;
  while (true) {
    const nextBoundary = Math.min(maxima[0], maxima[1], maxima[2]);
    const cellExit = Math.min(nextBoundary, maxDistance);
    const id = getBlock(cells[0], cells[1], cells[2]);
    if (isTargetable(id)) {
      const shapes = getSelectionShapes(id, cells[0], cells[1], cells[2]);
      if (!Array.isArray(shapes)) throw new TypeError('getSelectionShapes must return an array of block-local AABBs');
      if (shapes.length) {
        const hit = intersectShapes(origin, unit, cells, shapes, entryDistance, cellExit, maxDistance);
        if (hit) return makeHit(id, hit.distance, hit.normalAxis, hit.normalSign);
      }
    }

    if (!Number.isFinite(nextBoundary) || nextBoundary > maxDistance + TIE_EPSILON) break;
    const crossedAxes = [];
    for (let axis = 0; axis < 3; axis++) {
      if (Math.abs(maxima[axis] - nextBoundary) <= TIE_EPSILON) crossedAxes.push(axis);
    }
    if (!crossedAxes.length) break;

    // Exact edge/corner ties advance all tied axes. X/Y/Z order determines a
    // stable single face normal when the BlockHit contract permits only one.
    for (const axis of crossedAxes) {
      cells[axis] += steps[axis];
      if (!Number.isSafeInteger(cells[axis])) throw new RangeError('voxel raycast exceeded safe integer block coordinates');
      maxima[axis] += deltas[axis];
    }
    entryDistance = nextBoundary;
  }
  return null;
}