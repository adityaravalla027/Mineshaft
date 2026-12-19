import * as THREE from 'three';
import { BLOCKS, BLOCK_BY_ID, CONFIG } from '../core/config.js';

const S = CONFIG.CHUNK_SIZE, H = CONFIG.WORLD_HEIGHT;
const index = (x, y, z) => x + S * (z + S * y);

function createBuffers() {
  const buffer = () => ({ positions: [], normals: [], uvs: [], tileRects: [], indices: [] });
  return { opaque: buffer(), water: buffer() };
}

export class Chunk {
  constructor(world, cx, cz) {
    this.world = world;
    this.cx = cx;
    this.cz = cz;
    this.blocks = new Uint8Array(S * H * S);
    this.mesh = null;
    this.waterMesh = null;
    this.dirty = true;
    this.disposed = false;

    // Terrain and decoration are deliberately incremental.
    this.generated = false;
    this.generationStage = 'terrain';
    this.generationCursor = 0;

    // Meshes are built incrementally. Existing meshes remain visible until a
    // complete replacement has been constructed and attached successfully.
    this.meshBuild = null;
    this.voxelRevision = 0;
  }

  generateTerrainColumn(x, z) {
    const { generator } = this.world, wx = this.cx * S + x, wz = this.cz * S + z;
    const height = generator.heightAt(wx, wz), biome = generator.biomeAt(wx, wz);
    for (let y = 0; y <= height; y++) this.blocks[index(x, y, z)] = generator.blockAt(wx, y, wz, height, biome);
    for (let y = height + 1; y <= Math.min(CONFIG.SEA_LEVEL, H - 1); y++) this.blocks[index(x, y, z)] = BLOCKS.WATER.id;
  }

  decorateColumn(x, z) {
    const { generator } = this.world, wx = this.cx * S + x, wz = this.cz * S + z;
    if (Math.hypot(wx, wz) < 6 || !generator.treeAt(wx, wz)) return;
    const y = generator.heightAt(wx, wz) + 1;
    for (let dy = 0; dy < 4; dy++) if (y + dy < H) this.setLocal(x, y + dy, z, BLOCKS.WOOD.id);
    for (let dy = 2; dy <= 5; dy++) for (let dz = -2; dz <= 2; dz++) for (let dx = -2; dx <= 2; dx++) {
      const manhattan = Math.abs(dx) + Math.abs(dz) + (dy === 5 ? 1 : 0);
      if (manhattan < 5 && !(dx === 0 && dz === 0 && dy < 4) && y + dy < H) {
        this.setLocal(x + dx, y + dy, z + dz, BLOCKS.LEAVES.id);
      }
    }
  }

  /** Advance deterministic generation by a bounded number of columns. */
  stepGeneration(columnBudget = 4) {
    if (this.generated || this.disposed) return true;
    if (!Number.isSafeInteger(columnBudget) || columnBudget < 1) throw new RangeError('columnBudget must be a positive integer');
    let used = 0;
    while (used < columnBudget && !this.generated) {
      if (this.generationStage === 'terrain') {
        const cursor = this.generationCursor++, x = cursor % S, z = Math.floor(cursor / S);
        this.generateTerrainColumn(x, z);
        used++;
        if (this.generationCursor >= S * S) { this.generationStage = 'decoration'; this.generationCursor = 0; }
      } else {
        const width = S + 4, cursor = this.generationCursor++, x = (cursor % width) - 2, z = Math.floor(cursor / width) - 2;
        this.decorateColumn(x, z);
        used++;
        if (this.generationCursor >= width * width) {
          this.generated = true;
          this.generationStage = 'complete';
          this.world.applyEdits(this);
          this.markDirty();
        }
      }
    }
    return this.generated;
  }

  getLocal(x, y, z) {
    if (x < 0 || x >= S || z < 0 || z >= S || y < 0 || y >= H) return 0;
    return this.blocks[index(x, y, z)];
  }

  markDirty() {
    this.dirty = true;
    this.voxelRevision++;
    // A build based on an older voxel snapshot must never be published.
    this.meshBuild = null;
  }

  setLocal(x, y, z, id) {
    if (x < 0 || x >= S || z < 0 || z >= S || y < 0 || y >= H) return;
    const cell = index(x, y, z);
    if (this.blocks[cell] === id) return;
    this.blocks[cell] = id;
    this.markDirty();
  }

  beginRebuild() {
    if (this.disposed || !this.generated) return false;
    if (this.meshBuild?.revision === this.voxelRevision) return true;
    this.meshBuild = {
      revision: this.voxelRevision,
      buffers: createBuffers(),
      axis: 0,
      slice: -1,
      processedSlices: 0,
    };
    this.dirty = true;
    return true;
  }

  processMeshSlice(state) {
    const dims = [S, H, S];
    const axis = state.axis;
    const u = (axis + 1) % 3, v = (axis + 2) % 3;
    const maskWidth = dims[u], maskHeight = dims[v];
    const slice = state.slice++;
    const sample = (x, y, z) => this.world.getBlock(this.cx * S + x, y, this.cz * S + z);
    const isRendered = id => { const def = BLOCK_BY_ID[id]; return !!(id && def && (def.solid || def.fluid || def.plant)); };
    const isOpaque = id => { const def = BLOCK_BY_ID[id]; return !!(def?.solid && !def?.transparent && !def?.fluid); };
    const isFluid = id => !!BLOCK_BY_ID[id]?.fluid;
    const mask = new Int16Array(maskWidth * maskHeight);

    for (let j = 0; j < maskHeight; j++) for (let i = 0; i < maskWidth; i++) {
      const a = [0, 0, 0], b = [0, 0, 0];
      a[axis] = slice; b[axis] = slice + 1; a[u] = b[u] = i; a[v] = b[v] = j;
      const idA = sample(...a), idB = sample(...b);
      let face = 0;
      if (isRendered(idA) && idA !== idB) {
        if (isFluid(idA)) { if (!isRendered(idB)) face = idA; }
        else if (!isOpaque(idB) || BLOCK_BY_ID[idB]?.transparent) face = idA;
      }
      if (!face && isRendered(idB) && idA !== idB) {
        if (isFluid(idB)) { if (!isRendered(idA)) face = -idB; }
        else if (!isOpaque(idA) || BLOCK_BY_ID[idA]?.transparent) face = -idB;
      }
      mask[i + j * maskWidth] = face;
    }

    for (let j = 0; j < maskHeight; j++) for (let i = 0; i < maskWidth;) {
      const value = mask[i + j * maskWidth];
      if (!value) { i++; continue; }
      let width = 1;
      while (i + width < maskWidth && mask[i + width + j * maskWidth] === value) width++;
      let height = 1, done = false;
      while (j + height < maskHeight && !done) {
        for (let k = 0; k < width; k++) if (mask[i + k + (j + height) * maskWidth] !== value) { done = true; break; }
        if (!done) height++;
      }
      for (let yy = 0; yy < height; yy++) for (let xx = 0; xx < width; xx++) mask[i + xx + (j + yy) * maskWidth] = 0;

      const positive = value > 0, id = Math.abs(value), def = BLOCK_BY_ID[id];
      const target = def?.fluid ? state.buffers.water : state.buffers.opaque;
      const base = [0, 0, 0];
      base[axis] = slice + (positive ? 1 : 0); base[u] = i; base[v] = j;
      const p0 = base.slice(), p1 = base.slice(), p2 = base.slice(), p3 = base.slice();
      p1[u] += width; p2[u] += width; p2[v] += height; p3[v] += height;
      const vertices = positive ? [p0, p1, p2, p3] : [p0, p3, p2, p1];
      const offset = target.positions.length / 3;
      const normal = [0, 0, 0]; normal[axis] = positive ? 1 : -1;
      for (const point of vertices) {
        target.positions.push(point[0] + this.cx * S, point[1], point[2] + this.cz * S);
        target.normals.push(...normal);
      }
      const faceIndex = axis === 1 ? (positive ? 0 : 2) : 1;
      const uv = this.world.atlas.tileUV(id, faceIndex);
      target.uvs.push(0, 0, width, 0, width, height, 0, height);
      for (let q = 0; q < 4; q++) target.tileRects.push(...uv);
      target.indices.push(offset, offset + 1, offset + 2, offset, offset + 2, offset + 3);
      i += width;
    }
    state.processedSlices++;
  }

  finishRebuild(state) {
    if (this.disposed || state.revision !== this.voxelRevision || this.meshBuild !== state) return false;
    const makeGeometry = data => {
      const geometry = new THREE.BufferGeometry();
      geometry.setAttribute('position', new THREE.Float32BufferAttribute(data.positions, 3));
      geometry.setAttribute('normal', new THREE.Float32BufferAttribute(data.normals, 3));
      geometry.setAttribute('uv', new THREE.Float32BufferAttribute(data.uvs, 2));
      geometry.setAttribute('tileRect', new THREE.Float32BufferAttribute(data.tileRects, 4));
      geometry.setIndex(data.indices);
      if (data.positions.length) geometry.computeBoundingSphere();
      return geometry;
    };

    // Construct replacements before touching currently visible meshes.
    let opaqueGeometry, waterGeometry, nextOpaque, nextWater = null;
    try {
      opaqueGeometry = makeGeometry(state.buffers.opaque);
      waterGeometry = makeGeometry(state.buffers.water);
      nextOpaque = new THREE.Mesh(opaqueGeometry, this.world.material);
      nextOpaque.userData.chunk = this;
      nextOpaque.frustumCulled = true;
      if (state.buffers.water.positions.length) {
        nextWater = new THREE.Mesh(waterGeometry, this.world.waterMaterial);
        nextWater.userData.chunk = this;
        nextWater.frustumCulled = true;
      }
      this.world.scene.add(nextOpaque);
      if (nextWater) this.world.scene.add(nextWater);
    } catch (error) {
      if (nextOpaque) this.world.scene.remove(nextOpaque);
      if (nextWater) this.world.scene.remove(nextWater);
      opaqueGeometry?.dispose();
      waterGeometry?.dispose();
      throw error;
    }

    const oldMeshes = [this.mesh, this.waterMesh];
    this.mesh = nextOpaque;
    this.waterMesh = nextWater;
    for (const old of oldMeshes) if (old) { this.world.scene.remove(old); old.geometry.dispose(); }
    if (!nextWater) waterGeometry.dispose();
    this.dirty = false;
    this.meshBuild = null;
    return true;
  }

  /** Process a bounded number of greedy-meshing planes. */
  stepRebuild(sliceBudget = 1) {
    if (this.disposed || !this.generated) return true;
    if (!Number.isSafeInteger(sliceBudget) || sliceBudget < 1) throw new RangeError('sliceBudget must be a positive integer');
    if (!this.meshBuild || this.meshBuild.revision !== this.voxelRevision) this.beginRebuild();
    const state = this.meshBuild;
    let used = 0;
    while (used < sliceBudget && state.axis < 3) {
      if (state.slice >= [S, H, S][state.axis]) {
        state.axis++;
        state.slice = -1;
        continue;
      }
      this.processMeshSlice(state);
      used++;
    }
    while (state.axis < 3 && state.slice >= [S, H, S][state.axis]) {
      state.axis++;
      state.slice = -1;
    }
    if (state.axis >= 3) return this.finishRebuild(state);
    return false;
  }

  /** Compatibility helper for controlled tests/tools; runtime uses stepRebuild. */
  rebuild() {
    if (this.disposed || !this.generated) return false;
    while (!this.stepRebuild(16)) { /* deliberately synchronous compatibility path */ }
    return true;
  }

  dispose() {
    this.disposed = true;
    this.meshBuild = null;
    for (const mesh of [this.mesh, this.waterMesh]) if (mesh) {
      this.world.scene.remove(mesh);
      mesh.geometry.dispose();
    }
    this.mesh = null;
    this.waterMesh = null;
  }
}