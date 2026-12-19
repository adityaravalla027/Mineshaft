import * as THREE from 'three';

// Static original pixel-art atlas. The game-facing API and tile numbering stay
// unchanged so chunk meshing and the gameplay systems do not need modification.
const TILE = 16;
const COLS = 8;
const ROWS = 10;

export function createBlockAtlas() {
  const base = import.meta.env.BASE_URL || '/';
  const texture = new THREE.TextureLoader().load(`${base}textures/mineshaft-atlas.svg`);
  texture.magFilter = THREE.NearestFilter;
  texture.minFilter = THREE.NearestMipmapLinearFilter;
  texture.generateMipmaps = true;
  texture.colorSpace = THREE.SRGBColorSpace;
  texture.anisotropy = 2;

  return {
    texture,
    tileUV(blockId, face) {
      const tile = (blockId - 1) * 3 + face;
      const x = tile % COLS;
      const y = Math.floor(tile / COLS);
      const padX = 0.5 / (COLS * TILE);
      const padY = 0.5 / (ROWS * TILE);
      return [
        (x / COLS) + padX,
        (y / ROWS) + padY,
        ((x + 1) / COLS) - padX,
        ((y + 1) / ROWS) - padY,
      ];
    },
  };
}
