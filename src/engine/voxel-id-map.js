/**
 * Stable MAATI block IDs are save-file data. A concrete voxel engine may use
 * its own runtime IDs or string identifiers. This module owns the bijection
 * between those namespaces without assuming anything about Vlox internals.
 */
export const MAATI_BLOCK_REGISTRY_VERSION = 1;

function validEngineId(value) {
  return (typeof value === 'string' && value.length > 0)
    || (Number.isSafeInteger(value) && value >= 0);
}

export function createVoxelIdMap(entries, registryVersion = MAATI_BLOCK_REGISTRY_VERSION) {
  if (!Array.isArray(entries)) throw new TypeError('voxel ID mappings must be an array');
  if (!Number.isSafeInteger(registryVersion) || registryVersion < 1) {
    throw new RangeError('registryVersion must be a positive integer');
  }

  const maatiToEngine = new Map();
  const engineToMaati = new Map();
  for (const entry of entries) {
    if (!entry || !Number.isSafeInteger(entry.maatiId) || entry.maatiId < 0 || entry.maatiId > 255) {
      throw new TypeError('each mapping requires a MAATI uint8 block ID');
    }
    if (!validEngineId(entry.engineId)) {
      throw new TypeError('each mapping requires a non-empty string or non-negative integer engine ID');
    }
    if (maatiToEngine.has(entry.maatiId)) throw new Error(`duplicate MAATI block ID: ${entry.maatiId}`);
    if (engineToMaati.has(entry.engineId)) throw new Error(`duplicate engine voxel ID: ${entry.engineId}`);
    maatiToEngine.set(entry.maatiId, entry.engineId);
    engineToMaati.set(entry.engineId, entry.maatiId);
  }

  if (!maatiToEngine.has(0)) throw new Error('the MAATI air block (ID 0) must be mapped explicitly');
  const serialized = Object.freeze([...maatiToEngine.entries()]
    .sort(([a], [b]) => a - b)
    .map(([maatiId, engineId]) => Object.freeze({ maatiId, engineId })));

  return Object.freeze({
    registryVersion,
    get size() { return maatiToEngine.size; },
    toEngine(maatiId) {
      if (!maatiToEngine.has(maatiId)) throw new RangeError(`unknown MAATI block ID: ${maatiId}`);
      return maatiToEngine.get(maatiId);
    },
    toMaati(engineId) {
      if (!engineToMaati.has(engineId)) throw new RangeError(`unknown engine voxel ID: ${String(engineId)}`);
      return engineToMaati.get(engineId);
    },
    serialize() {
      return { registryVersion, entries: serialized.map(entry => ({ ...entry })) };
    },
  });
}

export function validateSerializedVoxelIdMap(value) {
  if (!value || typeof value !== 'object' || !Array.isArray(value.entries)) {
    return { valid: false, errors: ['serialized voxel ID map must contain an entries array'] };
  }
  if (value.registryVersion !== MAATI_BLOCK_REGISTRY_VERSION) {
    return { valid: false, errors: [`unsupported MAATI block registry version: ${value.registryVersion}`] };
  }
  try {
    createVoxelIdMap(value.entries, value.registryVersion);
    return { valid: true, errors: [] };
  } catch (error) {
    return { valid: false, errors: [error.message] };
  }
}