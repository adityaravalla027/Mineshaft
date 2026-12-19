import { BLOCKS } from '../core/config.js';

const STAGES = [BLOCKS.WHEAT_CROP, BLOCKS.WHEAT_CROP_1, BLOCKS.WHEAT_CROP_2, BLOCKS.WHEAT_CROP_3, BLOCKS.WHEAT_CROP_4];
const STAGE_BY_ID = new Map(STAGES.map((block, stage) => [block.id, stage]));

/**
 * Local crop simulation. Growth is deliberately persisted as block-stage edits,
 * so a save/load preserves the visible crop stage without a parallel save format.
 */
export class FarmingSystem {
  constructor({ growthSeconds = 55, scanRadius = 12 } = {}) {
    if (!Number.isFinite(growthSeconds) || growthSeconds <= 0) throw new RangeError('growthSeconds must be positive');
    if (!Number.isSafeInteger(scanRadius) || scanRadius < 1) throw new RangeError('scanRadius must be a positive integer');
    this.growthSeconds = growthSeconds;
    this.scanRadius = scanRadius;
    this.clock = 0;
    this.progress = new Map();
  }

  isWatered(world, x, y, z) {
    for (let dx = -4; dx <= 4; dx++) for (let dz = -4; dz <= 4; dz++) {
      if (world.getBlock(x + dx, y, z + dz) === BLOCKS.WATER.id) return true;
    }
    return false;
  }

  update(world, centerX, centerZ, dt) {
    if (!world || ![centerX, centerZ, dt].every(Number.isFinite) || dt < 0) throw new TypeError('invalid farming update');
    this.clock += dt;
    if (this.clock < 1) return 0;
    const elapsed = this.clock;
    this.clock = 0;
    let grown = 0;
    const cx = Math.floor(centerX), cz = Math.floor(centerZ), r = this.scanRadius;
    for (let x = cx - r; x <= cx + r; x++) for (let z = cz - r; z <= cz + r; z++) {
      for (let y = 1; y < 64; y++) {
        const id = world.getBlock(x, y, z), stage = STAGE_BY_ID.get(id);
        const key = `${x},${y},${z}`;
        if (stage === undefined || stage >= 4) { this.progress.delete(key); continue; }
        if (world.getBlock(x, y - 1, z) !== BLOCKS.FARMLAND.id) { this.progress.delete(key); continue; }
        if (!this.isWatered(world, x, y - 1, z)) continue;
        const progress = (this.progress.get(key) || 0) + elapsed;
        if (progress >= this.growthSeconds) {
          world.setBlock(x, y, z, STAGES[stage + 1].id);
          this.progress.delete(key);
          grown++;
        } else this.progress.set(key, progress);
      }
    }
    return grown;
  }

  serialize() {
    return [...this.progress.entries()]
      .sort(([a], [b]) => a.localeCompare(b))
      .map(([key, seconds]) => [key, seconds]);
  }

  restore(entries) {
    this.progress.clear();
    if (!Array.isArray(entries)) return 0;
    let restored = 0;
    for (const entry of entries.slice(0, 10000)) {
      if (!Array.isArray(entry) || entry.length !== 2 || typeof entry[0] !== 'string') continue;
      const parts = entry[0].split(',');
      if (parts.length !== 3 || !parts.every(part => /^-?\d+$/.test(part))) continue;
      const coords = parts.map(Number);
      const seconds = entry[1];
      if (!coords.every(Number.isSafeInteger) || !Number.isFinite(seconds) || seconds < 0 || seconds >= this.growthSeconds) continue;
      this.progress.set(entry[0], seconds);
      restored++;
    }
    return restored;
  }

  static stage(id) { return STAGE_BY_ID.get(id) ?? null; }
  static isCrop(id) { return STAGE_BY_ID.has(id); }
}