// Test-only stand-in for the small Three.js surface used during VoxelWorld
// construction and disposal. It does not implement geometry, materials or WebGL.
export const SRGBColorSpace = 'srgb';
export const NearestFilter = 'nearest';
export const NearestMipmapNearestFilter = 'nearest-mipmap-nearest';


export class MeshLambertMaterial {
  constructor(options = {}) { this.options = options; }
  dispose() { this.disposed = true; }
}

export class CanvasTexture {
  constructor(canvas) { this.image = canvas; }
  dispose() { this.disposed = true; }
}

export class Float32BufferAttribute {
  constructor(array, itemSize) { this.array = array; this.itemSize = itemSize; }
}

export class BufferGeometry {
  constructor() { this.attributes = {}; this.disposed = false; this.index = null; }
  setAttribute(name, attribute) { this.attributes[name] = attribute; return this; }
  setIndex(index) { this.index = index; return this; }
  computeBoundingSphere() { this.boundingSphereComputed = true; }
  dispose() { this.disposed = true; }
}

export class Mesh {
  constructor(geometry, material) { this.geometry = geometry; this.material = material; this.userData = {}; this.frustumCulled = true; }
}