import { BLOCKS, CONFIG } from '../core/config.js';
import { fbm2, hash2, hash3 } from './noise.js';

export class TerrainGenerator {
  constructor(seed) { this.seed = seed >>> 0; }
  heightAt(x, z) {
    const broad = fbm2(x*.006, z*.006, this.seed, 5);
    const detail = fbm2(x*.027, z*.027, this.seed+77, 3);
    const ridge = 1 - Math.abs(fbm2(x*.012, z*.012, this.seed+193, 4)*2-1);
    return Math.max(5, Math.min(CONFIG.WORLD_HEIGHT-10, Math.floor(13 + broad*22 + detail*5 + ridge*5)));
  }
  biomeAt(x,z) {
    const moisture = fbm2(x*.009,z*.009,this.seed+301,3);
    const temperature = fbm2(x*.007,z*.007,this.seed+607,3);
    if (temperature < .27) return 'HIGHLAND';
    if (moisture < .29) return 'DRY_GRASSLAND';
    if (moisture > .66) return 'DENSE_FOREST';
    return 'MONSOON_GRASSLAND';
  }
  blockAt(x,y,z,h=this.heightAt(x,z),biome=this.biomeAt(x,z)) {
    if (y < 0) return BLOCKS.BEDROCK.id;
    if (y >= CONFIG.WORLD_HEIGHT) return 0;
    if (y === 0) return BLOCKS.BEDROCK.id;
    if (y > h) return y <= CONFIG.SEA_LEVEL ? BLOCKS.WATER.id : 0;
    if (y === h) {
      if (h <= CONFIG.SEA_LEVEL+1) return BLOCKS.SAND.id;
      if (biome === 'HIGHLAND' && h > 35) return BLOCKS.SNOW.id;
      if (biome === 'DRY_GRASSLAND') return BLOCKS.SANDSTONE.id;
      if (biome === 'DENSE_FOREST') return BLOCKS.MUD.id;
      return BLOCKS.GRASS.id;
    }
    if (y >= h-4) return BLOCKS.DIRT.id;
    if (y < h-4) {
      const caveA = fbm2(x*.075 + y*.013, z*.075 - y*.009, this.seed+901, 3);
      const caveB = fbm2(x*.12 - y*.021, z*.12 + y*.018, this.seed+1201, 2);
      const cave = caveA > .69 && caveB > .48 && y > 5 && y < h-5;
      if (cave) return y < 9 && hash3(x,y,z,this.seed) > .996 ? BLOCKS.WATER.id : 0;
      const ore = hash3(x,y,z,this.seed+44);
      if (y < 26 && ore > .994) return BLOCKS.IRON_ORE.id;
      if (y < 42 && ore > .978) return BLOCKS.COAL_ORE.id;
      return BLOCKS.STONE.id;
    }
    return BLOCKS.STONE.id;
  }
  treeAt(x,z) {
    const biome = this.biomeAt(x,z), chance = biome === 'DENSE_FOREST' ? .035 : biome === 'MONSOON_GRASSLAND' ? .009 : .002;
    return this.heightAt(x,z) > CONFIG.SEA_LEVEL+1 && hash2(x,z,this.seed+707) < chance;
  }
}