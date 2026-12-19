import { BLOCKS, BLOCK_BY_ID } from '../core/config.js';

const EMPTY = Object.freeze([]);
const FULL_CUBE = Object.freeze([
  Object.freeze({ minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 1, maxZ: 1 }),
]);
const FARMLAND = Object.freeze([
  Object.freeze({ minX: 0, minY: 0, minZ: 0, maxX: 1, maxY: 15 / 16, maxZ: 1 }),
]);
// MAATI selection approximations for blocks without orientation/state data.
// These are independent from collision shapes and can be refined per block state.
const WHEAT_CROP = Object.freeze([
  Object.freeze({ minX: 0.125, minY: 0, minZ: 0.125, maxX: 0.875, maxY: 0.875, maxZ: 0.875 }),
]);
const TORCH = Object.freeze([
  Object.freeze({ minX: 0.4, minY: 0, minZ: 0.4, maxX: 0.6, maxY: 0.6, maxZ: 0.6 }),
]);

const SELECTION_SHAPES = new Map([
  [BLOCKS.AIR.id, EMPTY],
  [BLOCKS.WATER.id, EMPTY],
  [BLOCKS.FARMLAND.id, FARMLAND],
  [BLOCKS.WHEAT_CROP.id, WHEAT_CROP],
  [BLOCKS.WHEAT_CROP_1.id, WHEAT_CROP],
  [BLOCKS.WHEAT_CROP_2.id, WHEAT_CROP],
  [BLOCKS.WHEAT_CROP_3.id, WHEAT_CROP],
  [BLOCKS.WHEAT_CROP_4.id, WHEAT_CROP],
  [BLOCKS.TORCH.id, TORCH],
]);

/**
 * Return block-local ray-selection AABBs. This is intentionally distinct from
 * collision geometry: a block can be selectable without obstructing movement.
 * Stateful/oriented shapes must eventually receive their state as an argument.
 */
export function getBlockSelectionShapes(blockId) {
  if (SELECTION_SHAPES.has(blockId)) return SELECTION_SHAPES.get(blockId);
  return BLOCK_BY_ID[blockId]?.solid ? FULL_CUBE : EMPTY;
}

export const SELECTION_SHAPE_CONTRACT = Object.freeze({
  coordinateSpace: 'block-local',
  bounds: 'min-inclusive-max-exclusive-with-ray-boundary-tolerance',
  units: 'blocks',
  defaultSolidShape: 'full-cube',
  collisionIndependent: true,
});