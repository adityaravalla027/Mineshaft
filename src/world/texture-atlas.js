import * as THREE from 'three';
import { BLOCKS } from '../core/config.js';

// Original procedural pixel-art atlas. Each block receives top, side and bottom tiles.
const TILE = 16, COLS = 8, ROWS = Math.ceil((Object.keys(BLOCKS).length - 1) * 3 / COLS);
const clamp = n => Math.max(0, Math.min(255, n));
const rgb = n => [(n >> 16) & 255, (n >> 8) & 255, n & 255];
const shade = (c, d) => `rgb(${clamp(c[0]+d)},${clamp(c[1]+d)},${clamp(c[2]+d)})`;
const hash = (x,y,s) => { let n=(x*374761393+y*668265263+s*1442695041)|0; n=(n^(n>>>13))*1274126177; return (n^(n>>>16))>>>0; };

export function createBlockAtlas() {
  const canvas = document.createElement('canvas'); canvas.width=COLS*TILE; canvas.height=ROWS*TILE;
  const ctx=canvas.getContext('2d',{alpha:false}); ctx.imageSmoothingEnabled=false;
  const blocks=Object.values(BLOCKS).filter(b=>b.id>0);
  for(const block of blocks){
    const base=rgb(block.color), id=block.id;
    for(let face=0;face<3;face++){
      const tile=(id-1)*3+face, ox=(tile%COLS)*TILE, oy=Math.floor(tile/COLS)*TILE;
      for(let y=0;y<TILE;y++)for(let x=0;x<TILE;x++){
        const r=hash(x,y,id*7+face), noise=((r&15)-7)*2;
        let c=base;
        if(id===1 && face===0) c=[105,158,61];
        if(id===1 && face===1) c=y<4?[93,145,54]:[126,87,56];
        if(id===5 && face!==1) { const ring=((x-7.5)**2+(y-7.5)**2); c=ring<8?[190,143,83]:[119,72,39]; }
        if(id===6) c=[57,119,48];
        if(id===3||id===4||id===9||id===10||id===11||id===15) c=base;
        if(id===8) c=[54,133,184];
        if(id===22) c=[231,166,65];
        let d=noise;
        if(face===0)d+=12; if(face===2)d-=16;
        if(id===1&&face===1&&y>=4)d+=noise;
        ctx.fillStyle=shade(c,d);ctx.fillRect(ox+x,oy+y,1,1);
      }
      // Fine pixel edge accents give each cube a readable, tactile silhouette.
      ctx.fillStyle='rgba(255,255,255,.12)';ctx.fillRect(ox,oy,TILE,1);
      ctx.fillStyle='rgba(0,0,0,.16)';ctx.fillRect(ox,oy+TILE-1,TILE,1);
    }
  }
  const texture=new THREE.CanvasTexture(canvas); texture.magFilter=THREE.NearestFilter; texture.minFilter=THREE.NearestMipmapNearestFilter; texture.generateMipmaps=true; texture.colorSpace=THREE.SRGBColorSpace; texture.anisotropy=1;
  return {texture, tileUV(blockId,face){const tile=(blockId-1)*3+face;const x=tile%COLS,y=Math.floor(tile/COLS);const pad=.5/(COLS*TILE);return [(x/COLS)+pad,(y/ROWS)+pad,((x+1)/COLS)-pad,((y+1)/ROWS)-pad];}};
}