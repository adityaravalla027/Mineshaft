import { WORLD_COORDINATE_CONTRACT } from './coordinates.js';

/** Versioned boundary between MAATI gameplay and a concrete voxel engine. */
export const WORLD_PORT_CONTRACT = 'maati.world-port/5';
export const WORLD_PORT_ACCESS = Object.freeze({
  blockReads: 'synchronous',
  blockWrites: 'synchronous',
  picking: 'synchronous-authoritative',
  collisionSurface: 'synchronous',
  editPersistence: 'synchronous',
  meshBuild: 'incremental-budgeted',
});

const REQUIRED_METHODS = Object.freeze([
  'getBlock',
  'setBlock',
  'breakBlock',
  'getSurfaceHeight',
  'getCollisionSurface',
  'loadAround',
  'updateStreaming',
  'pickBlock',
  'serializeEdits',
  'restoreEdits',
  'dispose',
]);

const isFiniteVector = value => value &&
  Number.isFinite(value.x) && Number.isFinite(value.y) && Number.isFinite(value.z);
const isSafeCell = value => Number.isSafeInteger(value);

/** Validate the common BlockHit result returned by every engine adapter. */
export function validateBlockHit(hit, maxDistance = Infinity) {
  if (hit === null) return { valid: true, errors: [] };
  const errors = [];
  if (!hit || typeof hit !== 'object') return { valid: false, errors: ['hit must be an object or null'] };
  for (const axis of ['x', 'y', 'z']) if (!isSafeCell(hit[axis])) errors.push(`${axis} must be an integer block coordinate`);
  if (!Number.isSafeInteger(hit.id) || hit.id <= 0 || hit.id > 255) errors.push('id must be a non-air uint8 block id');
  const n = hit.normal;
  if (!isFiniteVector(n)) errors.push('normal must have finite x/y/z');
  else {
    const components = [n.x, n.y, n.z];
    const axisCount = components.filter(v => Math.abs(v) === 1).length;
    if (axisCount !== 1 || components.some(v => v !== 0 && Math.abs(v) !== 1)) errors.push('normal must be one of the six axis-aligned unit normals');
  }
  if (!isFiniteVector(hit.point)) errors.push('point must have finite x/y/z');
  if (!Number.isFinite(hit.distance) || hit.distance < 0 || hit.distance > maxDistance + 1e-6) errors.push('distance must be within the requested reach');
  return { valid: errors.length === 0, errors };
}

function assertCell(x, y, z) {
  if (![x, y, z].every(isSafeCell)) throw new TypeError('block access requires safe integer x/y/z coordinates');
}

/** Validate the full gameplay-facing contract before the game starts. */
export function validateWorldPort(port) {
  const errors = [];
  if (!port || typeof port !== 'object') {
    return { valid: false, errors: ['world port must be an object'] };
  }
  if (port.contract !== WORLD_PORT_CONTRACT) errors.push(`contract must equal ${WORLD_PORT_CONTRACT}`);
  if (port.coordinates?.units !== WORLD_COORDINATE_CONTRACT.units) errors.push('coordinates.units must be blocks');
  if (port.coordinates?.axisY !== WORLD_COORDINATE_CONTRACT.axisY) errors.push('coordinates.axisY must be up-positive');
  if (port.coordinates?.blockCell !== WORLD_COORDINATE_CONTRACT.blockCell) errors.push('coordinates.blockCell convention is incompatible');
  if (typeof port.seed !== 'number' || !Number.isSafeInteger(port.seed) || port.seed < 0 || port.seed > 0xffffffff) errors.push('seed must be an unsigned 32-bit integer');
  if (!port.engine || typeof port.engine.id !== 'string' || typeof port.engine.version !== 'string' || typeof port.engine.renderer !== 'string') errors.push('engine metadata must include id, version and renderer');
  for (const [capability, expected] of Object.entries(WORLD_PORT_ACCESS)) {
    if (port.access?.[capability] !== expected) errors.push(`access.${capability} must be ${expected}`);
  }
  for (const method of REQUIRED_METHODS) {
    if (typeof port[method] !== 'function') errors.push(`missing method: ${method}()`);
  }
  return { valid: errors.length === 0, errors };
}



/** Validate collision support returned by an engine for one X/Z sample. */
export function validateCollisionSurface(surface, x, z, maxY = Infinity) {
  const errors = [];
  if (![x, z].every(Number.isFinite)) errors.push('query x/z must be finite');
  if (!(Number.isFinite(maxY) || maxY === Infinity)) errors.push('query maxY must be finite or positive infinity');
  if (surface === null) return { valid: errors.length === 0, errors };
  if (!surface || typeof surface !== 'object') {
    errors.push('surface must be an object or null');
    return { valid: false, errors };
  }
  if (!Number.isSafeInteger(surface.x) || surface.x !== Math.floor(x)) errors.push('surface.x must match the queried block column');
  if (!Number.isSafeInteger(surface.z) || surface.z !== Math.floor(z)) errors.push('surface.z must match the queried block column');
  if (!Number.isSafeInteger(surface.blockY) || surface.blockY < 0) errors.push('surface.blockY must be a non-negative integer');
  if (!Number.isSafeInteger(surface.blockId) || surface.blockId <= 0 || surface.blockId > 255) errors.push('surface.blockId must be a non-air uint8 block id');
  if (!Number.isFinite(surface.y) || !Number.isSafeInteger(surface.blockY)
    || surface.y <= surface.blockY || surface.y > surface.blockY + 1 + 1e-6) {
    errors.push('surface.y must be the collision top inside its source block');
  }
  if (Number.isFinite(maxY) && Number.isFinite(surface.y) && surface.y > maxY + 1e-6) {
    errors.push('surface.y must not exceed the requested support ceiling');
  }
  return { valid: errors.length === 0, errors };
}

/**
 * Adapts the current Three.js-backed VoxelWorld to the stable MAATI contract.
 * This is intentionally an adapter, not a second source of world state.
 * The world object remains the sole owner of chunks and block edits.
 *
 * `pickBlock` forwards a renderer-neutral ray query to the concrete engine.
 * An adapter may use voxel-grid DDA or a native engine selection API, but it
 * must resolve against authoritative voxel state (not stale render meshes)
 * and return the normalized BlockHit record. Gameplay never inspects renderer nodes.
 */
export function createLegacyWorldPort(world) {
  if (!world || typeof world !== 'object') {
    throw new TypeError('createLegacyWorldPort expects a VoxelWorld-like object');
  }
  const dependencies = [
    'getBlock', 'setBlock', 'breakBlock', 'getCollisionSurface', 'loadAround', 'updateStreaming',
    'pickBlock', 'serializeEdits', 'restoreEdits', 'dispose',
  ];
  const missing = dependencies.filter(name => typeof world[name] !== 'function');
  if (missing.length) throw new TypeError(`legacy world is missing methods: ${missing.join(', ')}`);
  if (typeof world.generator?.heightAt !== 'function') {
    throw new TypeError('legacy world is missing generator.heightAt()');
  }
  if (!Number.isSafeInteger(world.seed) || world.seed < 0 || world.seed > 0xffffffff) {
    throw new TypeError('legacy world seed must be an unsigned 32-bit integer');
  }

  const port = {
    contract: WORLD_PORT_CONTRACT,
    engine: Object.freeze({ id: 'maati-three-legacy', version: '0.6.14', renderer: 'three.js' }),
    coordinates: WORLD_COORDINATE_CONTRACT,
    access: WORLD_PORT_ACCESS,
    get seed() { return world.seed >>> 0; },
    getBlock(x, y, z) { assertCell(x, y, z); return world.getBlock(x, y, z); },
    setBlock(x, y, z, blockId) {
      assertCell(x, y, z);
      if (!Number.isSafeInteger(blockId) || blockId < 0 || blockId > 255) throw new RangeError('blockId must be a uint8 integer');
      return world.setBlock(x, y, z, blockId);
    },
    breakBlock(x, y, z) { assertCell(x, y, z); return world.breakBlock(x, y, z); },
    getSurfaceHeight(x, z) {
      if (!Number.isFinite(x) || !Number.isFinite(z)) throw new TypeError('surface query requires finite x/z');
      return world.generator.heightAt(x, z);
    },
    getCollisionSurface(x, z, maxY = Infinity) {
      if (!Number.isFinite(x) || !Number.isFinite(z)) throw new TypeError('collision surface query requires finite x/z');
      if (!(Number.isFinite(maxY) || maxY === Infinity)) throw new TypeError('collision surface maxY must be finite or positive infinity');
      const surface = world.getCollisionSurface(x, z, maxY);
      const validation = validateCollisionSurface(surface, x, z, maxY);
      if (!validation.valid) throw new Error(`Engine returned an invalid collision surface: ${validation.errors.join('; ')}`);
      return surface;
    },
    loadAround(x, z, radius) {
      if (![x, z].every(Number.isFinite)) throw new TypeError('loadAround requires finite x/z');
      if (radius !== undefined && (!Number.isSafeInteger(radius) || radius < 0)) throw new RangeError('radius must be a non-negative integer');
      return world.loadAround(x, z, radius);
    },
    /** Advance generation and resumable mesh jobs; budgetMs is a soft CPU time budget. */
    updateStreaming(x, z, budgetMs) {
      if (![x, z].every(Number.isFinite)) throw new TypeError('updateStreaming requires finite x/z');
      if (budgetMs !== undefined && (!Number.isFinite(budgetMs) || budgetMs < 0)) throw new RangeError('mesh budget must be a non-negative finite number of milliseconds');
      return world.updateStreaming(x, z, budgetMs);
    },
    pickBlock(query) {
      if (!query || !isFiniteVector(query.origin) || !isFiniteVector(query.direction)) throw new TypeError('pickBlock requires finite origin and direction');
      if (!Number.isFinite(query.maxDistance) || query.maxDistance <= 0) throw new RangeError('pickBlock maxDistance must be positive and finite');
      const hit = world.pickBlock(query);
      const result = validateBlockHit(hit, query.maxDistance);
      if (!result.valid) throw new Error(`Engine returned an invalid BlockHit: ${result.errors.join('; ')}`);
      return hit;
    },
    serializeEdits() { return world.serializeEdits(); },
    restoreEdits(entries) { return world.restoreEdits(entries); },
    dispose() { return world.dispose(); },
  };

  const result = validateWorldPort(port);
  if (!result.valid) throw new Error(`Invalid legacy world adapter: ${result.errors.join('; ')}`);
  return Object.freeze(port);
}