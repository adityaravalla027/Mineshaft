import { BLOCKS, BLOCK_BY_ID } from '../core/config.js';

const EMPTY = Object.freeze([]);
const FULL_CUBE = Object.freeze([
  Object.freeze({ minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 1, maxZ: 1 }),
]);
const FARMLAND = Object.freeze([
  Object.freeze({ minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 15 / 16, maxZ: 1 }),
]);

// Explicit overrides are kept separate from the saved block registry. New
// blocks default to a full cube only when their registry entry is solid.
const COLLISION_LEVELS = new WeakMap();

const COLLISION_SHAPES = new Map([
  [BLOCKS.AIR.id, EMPTY],
  [BLOCKS.WATER.id, EMPTY],
  [BLOCKS.WHEAT_CROP.id, EMPTY],
  [BLOCKS.WHEAT_CROP_1.id, EMPTY],
  [BLOCKS.WHEAT_CROP_2.id, EMPTY],
  [BLOCKS.WHEAT_CROP_3.id, EMPTY],
  [BLOCKS.WHEAT_CROP_4.id, EMPTY],
  [BLOCKS.TORCH.id, EMPTY],
  [BLOCKS.FARMLAND.id, FARMLAND],
]);

export function getBlockCollisionShapes(blockId) {
  if (COLLISION_SHAPES.has(blockId)) return COLLISION_SHAPES.get(blockId);
  return BLOCK_BY_ID[blockId]?.solid ? FULL_CUBE : EMPTY;
}


/** Descending Y indices whose cached column cells contain collision shapes. */
export function getCollisionLevels(column) {
  if (!(column instanceof Uint8Array)) throw new TypeError('collision levels require a Uint8Array column');
  const cached = COLLISION_LEVELS.get(column);
  if (cached) return cached;
  const levels = [];
  for (let y = column.length - 1; y >= 0; y--) {
    if (getBlockCollisionShapes(column[y]).length) levels.push(y);
  }
  const result = Object.freeze(levels);
  COLLISION_LEVELS.set(column, result);
  return result;
}

/** Highest box top covering a sample point in block-local X/Z coordinates. */
export function getCollisionShapeTopAtPoint(shapes, localX, localZ) {
  if (!Array.isArray(shapes)) throw new TypeError('collision shapes must be an array');
  if (![localX, localZ].every(Number.isFinite) || localX < 0 || localX >= 1 || localZ < 0 || localZ >= 1) {
    throw new RangeError('local X/Z sample must be finite and inside the unit block');
  }
  let top = null;
  for (const shape of shapes) {
    if (localX >= shape.minX && localX < shape.maxX && localZ >= shape.minZ && localZ < shape.maxZ) {
      top = top === null ? shape.maxY : Math.max(top, shape.maxY);
    }
  }
  return top;
}

/** Highest block-local collision surface, or null when the block is non-colliding. */
export function getBlockCollisionTop(blockId) {
  const shapes = getBlockCollisionShapes(blockId);
  if (!shapes.length) return null;
  return shapes.reduce((top, shape) => Math.max(top, shape.maxY), -Infinity);
}

/** Test a world-space player AABB against one block's local collision boxes. */
export function intersectsBlockCollision(aabb, blockId, blockX, blockY, blockZ, epsilon = 1e-9) {
  if (!aabb || ![aabb.minX, aabb.minY, aabb.minZ, aabb.maxX, aabb.maxY, aabb.maxZ].every(Number.isFinite)) {
    throw new TypeError('collision query requires a finite AABB');
  }
  if (![blockX, blockY, blockZ].every(Number.isSafeInteger)) {
    throw new TypeError('collision block coordinates must be safe integers');
  }
  if (!Number.isFinite(epsilon) || epsilon < 0) throw new RangeError('collision epsilon must be finite and non-negative');
  if (aabb.minX > aabb.maxX || aabb.minY > aabb.maxY || aabb.minZ > aabb.maxZ) {
    throw new RangeError('collision AABB minima must not exceed maxima');
  }
  for (const shape of getBlockCollisionShapes(blockId)) {
    const minX = blockX + shape.minX, maxX = blockX + shape.maxX;
    const minY = blockY + shape.minY, maxY = blockY + shape.maxY;
    const minZ = blockZ + shape.minZ, maxZ = blockZ + shape.maxZ;
    if (aabb.maxX > minX + epsilon && aabb.minX < maxX - epsilon
      && aabb.maxY > minY + epsilon && aabb.minY < maxY - epsilon
      && aabb.maxZ > minZ + epsilon && aabb.minZ < maxZ - epsilon) return true;
  }
  return false;
}

export const COLLISION_SHAPE_CONTRACT = Object.freeze({
  coordinateSpace: 'block-local',
  bounds: 'min-inclusive-max-exclusive-with-epsilon',
  units: 'blocks',
  defaultSolidShape: 'full-cube',
});



/**
 * Resolve procedural-terrain fallback support without snapping an actor upward.
 * A real collision surface is preferred; this helper only covers absent cached
 * surfaces while chunks are pending or an actor is over non-colliding terrain.
 */
export function resolveGroundFallback(terrainSurfaceY, maxSupportY = Infinity, currentY = terrainSurfaceY) {
  if (!Number.isFinite(terrainSurfaceY) || !Number.isFinite(currentY)) {
    throw new TypeError('ground fallback heights must be finite');
  }
  if (!(Number.isFinite(maxSupportY) || maxSupportY === Infinity)) {
    throw new RangeError('maximum support height must be finite or positive infinity');
  }
  return terrainSurfaceY <= maxSupportY + 1e-6 ? terrainSurfaceY : currentY;
}

/**
 * Find the highest collision surface under a point in one voxel column.
 * The local band covers the expected terrain height first; the full-column
 * fallback preserves correctness for deep edits or unusual structures.
 */
export function findCollisionSurface({
  getBlock, x, z, estimateY, worldHeight, searchAbove = 8, searchBelow = 8, maxY = Infinity,
}) {
  if (typeof getBlock !== 'function') throw new TypeError('getBlock must be a function');
  if (![x, z, estimateY].every(Number.isFinite)) throw new TypeError('surface query coordinates must be finite');
  if (!Number.isSafeInteger(worldHeight) || worldHeight < 1) throw new RangeError('worldHeight must be a positive integer');
  if (!(Number.isFinite(maxY) || maxY === Infinity)) throw new RangeError('maxY must be finite or positive infinity');
  if (!Number.isSafeInteger(searchAbove) || searchAbove < 0 || !Number.isSafeInteger(searchBelow) || searchBelow < 0) {
    throw new RangeError('surface search ranges must be non-negative integers');
  }

  const blockX = Math.floor(x), blockZ = Math.floor(z);
  const localX = x - blockX, localZ = z - blockZ;
  const high = Math.min(worldHeight - 1, Math.floor(estimateY) + searchAbove, Math.floor(maxY));
  const low = Math.max(0, Math.floor(estimateY) - searchBelow);
  const checked = new Set();

  const inspect = blockY => {
    checked.add(blockY);
    const blockId = getBlock(blockX, blockY, blockZ);
    let top = null;
    for (const shape of getBlockCollisionShapes(blockId)) {
      const coversPoint = localX >= shape.minX && localX < shape.maxX
        && localZ >= shape.minZ && localZ < shape.maxZ;
      if (coversPoint && (top === null || shape.maxY > top)) top = shape.maxY;
    }
    return top === null || blockY + top > maxY + 1e-6 ? null : Object.freeze({
      x: blockX, z: blockZ, blockY, y: blockY + top, blockId,
    });
  };

  for (let y = high; y >= low; y--) {
    const surface = inspect(y);
    if (surface) return surface;
  }
  // The fallback is rare (deep player edits, unusual builds or caves).
  // Preserve topmost-surface semantics without paying this cost on every query.
  for (let y = worldHeight - 1; y >= 0; y--) {
    if (checked.has(y)) continue;
    const surface = inspect(y);
    if (surface) return surface;
  }
  return null;
}


/**
 * Bounded LRU storage for vertical block-ID columns used by entity grounding.
 * The cached data is block IDs, not a precomputed top surface, so callers may
 * query different X/Z positions inside the same voxel column safely.
 */
export class CollisionColumnCache {
  constructor(maxEntries = 512) {
    if (!Number.isSafeInteger(maxEntries) || maxEntries < 1) {
      throw new RangeError('maxEntries must be a positive integer');
    }
    this.maxEntries = maxEntries;
    this.columns = new Map();
  }

  getOrCreate(x, z, createColumn) {
    if (!Number.isSafeInteger(x) || !Number.isSafeInteger(z)) {
      throw new TypeError('collision column keys must be safe integer coordinates');
    }
    if (typeof createColumn !== 'function') throw new TypeError('createColumn must be a function');
    const key = `${x},${z}`;
    if (this.columns.has(key)) {
      const value = this.columns.get(key);
      this.columns.delete(key);
      this.columns.set(key, value);
      return value;
    }

    const value = createColumn();
    if (!(value instanceof Uint8Array)) throw new TypeError('collision column must be a Uint8Array');
    this.columns.set(key, value);
    while (this.columns.size > this.maxEntries) {
      this.columns.delete(this.columns.keys().next().value);
    }
    return value;
  }

  invalidate(x, z) {
    if (!Number.isSafeInteger(x) || !Number.isSafeInteger(z)) {
      throw new TypeError('collision column keys must be safe integer coordinates');
    }
    return this.columns.delete(`${x},${z}`);
  }

  clear() { this.columns.clear(); }
  get size() { return this.columns.size; }
}