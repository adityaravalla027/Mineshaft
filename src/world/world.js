import * as THREE from 'three';
import { Chunk } from './chunk.js';
import { TerrainGenerator } from './generator.js';
import { CONFIG, BLOCKS, BLOCK_BY_ID } from '../core/config.js';
import { createBlockAtlas } from './texture-atlas.js';
import { runRoundRobinBudget } from './work-budget.js';
import { CollisionColumnCache, getCollisionLevels, getCollisionShapeTopAtPoint, getBlockCollisionShapes } from '../engine/collision-shapes.js';
import { raycastVoxels } from '../engine/voxel-raycast.js';
import { getBlockSelectionShapes } from '../engine/selection-shapes.js';

export class VoxelWorld {
  constructor(scene,seed) {
    this.scene=scene;this.seed=seed>>>0;this.generator=new TerrainGenerator(this.seed);this.chunks=new Map();
    
    this.atlas=createBlockAtlas();this.material=this.createTiledMaterial({map:this.atlas.texture});this.waterMaterial=this.createTiledMaterial({map:this.atlas.texture,transparent:true,opacity:.82,depthWrite:false});this.edits=new Map();this.editsByChunk=new Map();this.terrainColumnCache=new Map();this.collisionColumnCache=new CollisionColumnCache(CONFIG.COLLISION_COLUMN_CACHE_MAX_ENTRIES);this.pending=new Set();this.meshBuilds=new Map();this.meshTaskOrder=[];this.meshOrderDirty=true;this.meshPriorityChunkX=null;this.meshPriorityChunkZ=null;this.lastMeshKey=null;this.generationPending=new Set();this.generationTaskOrder=[];this.generationOrderDirty=true;this.priorityChunkX=null;this.priorityChunkZ=null;this.lastGenerationKey=null;
  }
  createTiledMaterial(options) {
    const material=new THREE.MeshLambertMaterial(options);
    material.onBeforeCompile=(shader)=>{
      shader.vertexShader=shader.vertexShader.replace(
        '#include <common>',
        '#include <common>\nattribute vec4 tileRect;\nvarying vec4 vTileRect;\nvarying vec2 vTileUv;'
      ).replace(
        '#include <uv_vertex>',
        '#include <uv_vertex>\nvTileRect = tileRect;\nvTileUv = uv;'
      );
      shader.fragmentShader=shader.fragmentShader.replace(
        '#include <common>',
        '#include <common>\nvarying vec4 vTileRect;\nvarying vec2 vTileUv;'
      ).replace(
        '#include <map_fragment>',
        '#ifdef USE_MAP\nvec2 maatiUv = mix(vTileRect.xy, vTileRect.zw, fract(vTileUv));\nvec4 sampledDiffuseColor = texture2D(map, maatiUv);\ndiffuseColor *= sampledDiffuseColor;\n#endif'
      );
    };
    material.customProgramCacheKey=()=> 'maati-tile-repeat-v1';
    return material;
  }
  key(cx,cz){return `${cx},${cz}`;}
  coords(x,z){return [Math.floor(x/CONFIG.CHUNK_SIZE),Math.floor(z/CONFIG.CHUNK_SIZE)];}
  getChunk(cx,cz){return this.chunks.get(this.key(cx,cz));}
  ensureChunk(cx,cz){const k=this.key(cx,cz);if(this.chunks.has(k))return this.chunks.get(k);const c=new Chunk(this,cx,cz);this.chunks.set(k,c);this.generationPending.add(k);this.generationOrderDirty=true;return c;}
  applyEdits(chunk){const bucket=this.editsByChunk.get(this.key(chunk.cx,chunk.cz));if(!bucket)return;for(const [k,id] of bucket){const [x,y,z]=k.split(',').map(Number);chunk.setLocal(x-chunk.cx*CONFIG.CHUNK_SIZE,y,z-chunk.cz*CONFIG.CHUNK_SIZE,id);}}
  getTerrainColumn(bx,bz){
    const key=`${bx},${bz}`;
    let column=this.terrainColumnCache.get(key);
    if(column){this.terrainColumnCache.delete(key);this.terrainColumnCache.set(key,column);return column;}
    const height=this.generator.heightAt(bx,bz),biome=this.generator.biomeAt(bx,bz);
    column=new Uint8Array(CONFIG.WORLD_HEIGHT);
    for(let y=0;y<CONFIG.WORLD_HEIGHT;y++)column[y]=this.generator.blockAt(bx,y,bz,height,biome);
    this.terrainColumnCache.set(key,column);
    while(this.terrainColumnCache.size>CONFIG.TERRAIN_COLUMN_CACHE_MAX_ENTRIES)this.terrainColumnCache.delete(this.terrainColumnCache.keys().next().value);
    return column;
  }
  getBlock(x,y,z){
    if(y<0)return BLOCKS.BEDROCK.id;
    if(y>=CONFIG.WORLD_HEIGHT)return 0;
    const [cx,cz]=this.coords(x,z),chunk=this.getChunk(cx,cz),key=`${x},${y},${z}`;
    if(chunk?.generated)return chunk.getLocal(x-cx*CONFIG.CHUNK_SIZE,y,z-cz*CONFIG.CHUNK_SIZE);
    if(this.edits.has(key))return this.edits.get(key);
    return this.getTerrainColumn(x,z)[y];
  }
  getCollisionColumn(bx,bz){
    return this.collisionColumnCache.getOrCreate(bx,bz,()=>{
      const column=new Uint8Array(CONFIG.WORLD_HEIGHT);
      const [cx,cz]=this.coords(bx,bz),chunk=this.getChunk(cx,cz);
      if(chunk?.generated){
        for(let y=0;y<CONFIG.WORLD_HEIGHT;y++)column[y]=chunk.getLocal(bx-cx*CONFIG.CHUNK_SIZE,y,bz-cz*CONFIG.CHUNK_SIZE);
        return column;
      }
      // Pending chunks are read from cached deterministic terrain plus the
      // authoritative edit journal; never expose a partially generated buffer.
      for(let y=0;y<CONFIG.WORLD_HEIGHT;y++)column[y]=this.getBlock(bx,y,bz);
      return column;
    });
  }
  getCollisionSurface(x,z,maxY=Infinity){
    if(!Number.isFinite(x)||!Number.isFinite(z))throw new TypeError('collision surface query requires finite x/z');
    if(!(Number.isFinite(maxY)||maxY===Infinity))throw new TypeError('collision surface maxY must be finite or positive infinity');
    const bx=Math.floor(x),bz=Math.floor(z),localX=x-bx,localZ=z-bz;
    const column=this.getCollisionColumn(bx,bz);
    const highestBlockY=Math.min(CONFIG.WORLD_HEIGHT-1,Math.floor(maxY));
    for(const y of getCollisionLevels(column)){
      if(y>highestBlockY)continue;
      const blockId=column[y];
      const top=getCollisionShapeTopAtPoint(getBlockCollisionShapes(blockId),localX,localZ);
      if(top!==null&&y+top<=maxY+1e-6)return Object.freeze({x:bx,z:bz,blockY:y,y:y+top,blockId});
    }
    return null;
  }
  /** Renderer-independent voxel-grid raycast; block data remains authoritative during mesh rebuilds. */
  pickBlock({origin,direction,maxDistance}){
    return raycastVoxels({
      origin,
      direction,
      maxDistance,
      getBlock:(x,y,z)=>this.getBlock(x,y,z),
      isTargetable:id=>{const def=BLOCK_BY_ID[id];return !!(def&&(def.solid||def.plant)&&!def.fluid);},
      getSelectionShapes:id=>getBlockSelectionShapes(id),
    });
  }
  setBlock(x,y,z,id){if(![x,y,z].every(Number.isSafeInteger)||y<=0||y>=CONFIG.WORLD_HEIGHT||!Number.isInteger(id)||!BLOCK_BY_ID[id])return false;const [cx,cz]=this.coords(x,z),c=this.ensureChunk(cx,cz),k=`${x},${y},${z}`;if(c.generated)c.setLocal(x-cx*CONFIG.CHUNK_SIZE,y,z-cz*CONFIG.CHUNK_SIZE,id);this.edits.set(k,id);this.collisionColumnCache.invalidate(x,z);const ck=this.key(cx,cz);if(!this.editsByChunk.has(ck))this.editsByChunk.set(ck,new Map());this.editsByChunk.get(ck).set(k,id);if(c.generated)this.markBoundaryDirty(c,x-cx*CONFIG.CHUNK_SIZE,z-cz*CONFIG.CHUNK_SIZE);return true;}
  breakBlock(x,y,z){const old=this.getBlock(x,y,z);if(!old||old===BLOCKS.BEDROCK.id)return 0;this.setBlock(x,y,z,0);return old;}
  markBoundaryDirty(c,lx,lz){if(lx===0){const n=this.getChunk(c.cx-1,c.cz);if(n?.generated){n.markDirty();this.pending.add(this.key(n.cx,n.cz));}}if(lx===15){const n=this.getChunk(c.cx+1,c.cz);if(n?.generated){n.markDirty();this.pending.add(this.key(n.cx,n.cz));}}if(lz===0){const n=this.getChunk(c.cx,c.cz-1);if(n?.generated){n.markDirty();this.pending.add(this.key(n.cx,n.cz));}}if(lz===15){const n=this.getChunk(c.cx,c.cz+1);if(n?.generated){n.markDirty();this.pending.add(this.key(n.cx,n.cz));}}}
  loadAround(x,z,r=CONFIG.RENDER_DISTANCE){const [pcx,pcz]=this.coords(x,z);let count=0;for(let ring=0;ring<=r;ring++)for(let dz=-ring;dz<=ring;dz++)for(let dx=-ring;dx<=ring;dx++){if(Math.max(Math.abs(dx),Math.abs(dz))!==ring)continue;const c=this.ensureChunk(pcx+dx,pcz+dz);if(c.generated&&c.dirty)this.pending.add(this.key(c.cx,c.cz));count++;}return count;}
  updateStreaming(x,z,budgetMs=CONFIG.CHUNK_MESH_BUDGET_MS){
    if(![x,z].every(Number.isFinite))throw new TypeError('streaming position must be finite');
    if(!Number.isFinite(budgetMs)||budgetMs<0)throw new RangeError('mesh budget must be a non-negative finite number of milliseconds');
    const [pcx,pcz]=this.coords(x,z);
    for(let dz=-CONFIG.RENDER_DISTANCE;dz<=CONFIG.RENDER_DISTANCE;dz++)for(let dx=-CONFIG.RENDER_DISTANCE;dx<=CONFIG.RENDER_DISTANCE;dx++)this.ensureChunk(pcx+dx,pcz+dz);
    for(const [k,c] of this.chunks){
      if(Math.abs(c.cx-pcx)>CONFIG.UNLOAD_DISTANCE||Math.abs(c.cz-pcz)>CONFIG.UNLOAD_DISTANCE){
        c.dispose();this.chunks.delete(k);this.pending.delete(k);
        if(this.meshBuilds.delete(k))this.meshOrderDirty=true;
        if(this.generationPending.delete(k))this.generationOrderDirty=true;
      }
    }
    if(this.generationOrderDirty||this.priorityChunkX!==pcx||this.priorityChunkZ!==pcz){
      const centerX=(pcx+0.5)*CONFIG.CHUNK_SIZE,centerZ=(pcz+0.5)*CONFIG.CHUNK_SIZE;
      this.generationTaskOrder=[...this.generationPending].map(key=>{const chunk=this.chunks.get(key);return chunk&&!chunk.generated&&!chunk.disposed?{key,step:columns=>chunk.stepGeneration(columns),distance:(chunk.cx*CONFIG.CHUNK_SIZE+CONFIG.CHUNK_SIZE/2-centerX)**2+(chunk.cz*CONFIG.CHUNK_SIZE+CONFIG.CHUNK_SIZE/2-centerZ)**2}:null;}).filter(Boolean);
      this.generationTaskOrder.sort((a,b)=>a.distance-b.distance||a.key.localeCompare(b.key));
      this.priorityChunkX=pcx;this.priorityChunkZ=pcz;this.generationOrderDirty=false;
    }
    const generation=runRoundRobinBudget(this.generationTaskOrder,{budgetMs:CONFIG.CHUNK_GENERATION_BUDGET_MS,sliceSize:CONFIG.CHUNK_GENERATION_COLUMNS_PER_SLICE,startAfterKey:this.lastGenerationKey});
    this.lastGenerationKey=generation.lastTaskKey??this.lastGenerationKey;
    for(const task of generation.completed){
      this.generationPending.delete(task.key);this.generationOrderDirty=true;this.pending.add(task.key);
      const chunk=this.chunks.get(task.key);
      if(chunk){
        // Completed terrain/decorations become authoritative together.
        this.collisionColumnCache.clear();
        for(const [dx,dz] of [[-1,-1],[-1,0],[-1,1],[0,-1],[0,1],[1,-1],[1,0],[1,1]]){
          const neighbor=this.getChunk(chunk.cx+dx,chunk.cz+dz);
          if(neighbor?.generated){neighbor.markDirty();this.pending.add(this.key(neighbor.cx,neighbor.cz));}
        }
      }
    }

    // Start rebuild jobs from dirty completed chunks. Existing visible meshes
    // remain attached while each replacement is built plane by plane.
    for(const [key,chunk] of this.chunks)if(chunk.generated&&chunk.dirty&&!this.meshBuilds.has(key))this.pending.add(key);
    for(const key of [...this.pending]){
      const chunk=this.chunks.get(key);
      if(!chunk||chunk.disposed||!chunk.generated||!chunk.dirty){this.pending.delete(key);continue;}
      if(!this.meshBuilds.has(key)){
        chunk.beginRebuild();
        this.meshBuilds.set(key,chunk);
        this.meshOrderDirty=true;
      }
      this.pending.delete(key);
    }

    let meshesBuilt=0,meshSlices=0;
    if(budgetMs>0&&this.meshBuilds.size){
      if(this.meshOrderDirty||this.meshPriorityChunkX!==pcx||this.meshPriorityChunkZ!==pcz){
        const centerX=(pcx+0.5)*CONFIG.CHUNK_SIZE,centerZ=(pcz+0.5)*CONFIG.CHUNK_SIZE;
        this.meshTaskOrder=[...this.meshBuilds].map(([key,chunk])=>({key,distance:(chunk.cx*CONFIG.CHUNK_SIZE+CONFIG.CHUNK_SIZE/2-centerX)**2+(chunk.cz*CONFIG.CHUNK_SIZE+CONFIG.CHUNK_SIZE/2-centerZ)**2,step:slices=>chunk.stepRebuild(slices)}));
        this.meshTaskOrder.sort((a,b)=>a.distance-b.distance||a.key.localeCompare(b.key));
        this.meshPriorityChunkX=pcx;this.meshPriorityChunkZ=pcz;this.meshOrderDirty=false;
      }
      const meshWork=runRoundRobinBudget(this.meshTaskOrder,{budgetMs,sliceSize:1,startAfterKey:this.lastMeshKey});
      this.lastMeshKey=meshWork.lastTaskKey??this.lastMeshKey;
      meshSlices=meshWork.slices;
      for(const task of meshWork.completed){
        if(this.meshBuilds.delete(task.key)){meshesBuilt++;this.meshOrderDirty=true;}
      }
    }
    return {generationSlices:generation.slices,completedChunks:generation.completed.length,meshSlices,meshesBuilt,remainingChunks:this.generationPending.size,queuedMeshes:this.pending.size,activeMeshes:this.meshBuilds.size};
  }
  serializeEdits(){return [...this.edits.entries()];}
  dispose(){for(const chunk of this.chunks.values())chunk.dispose();this.chunks.clear();this.pending.clear();this.meshBuilds.clear();this.meshTaskOrder.length=0;this.meshOrderDirty=true;this.meshPriorityChunkX=null;this.meshPriorityChunkZ=null;this.lastMeshKey=null;this.generationPending.clear();this.generationTaskOrder.length=0;this.generationOrderDirty=true;this.terrainColumnCache.clear();this.collisionColumnCache.clear();this.lastGenerationKey=null;this.material.dispose();this.waterMaterial.dispose();this.atlas.texture.dispose();}
  restoreEdits(entries){this.edits=new Map();this.editsByChunk.clear();this.collisionColumnCache.clear();for(const entry of entries||[]){if(!Array.isArray(entry)||entry.length!==2||typeof entry[0]!=='string')continue;const parts=entry[0].split(',');if(parts.length!==3)continue;const [x,y,z]=parts.map(Number),id=entry[1];if(![x,y,z].every(Number.isSafeInteger)||y<=0||y>=CONFIG.WORLD_HEIGHT||!Number.isInteger(id)||!BLOCK_BY_ID[id])continue;const k=`${x},${y},${z}`,[cx,cz]=this.coords(x,z),ck=this.key(cx,cz);this.edits.set(k,id);if(!this.editsByChunk.has(ck))this.editsByChunk.set(ck,new Map());this.editsByChunk.get(ck).set(k,id);}for(const c of this.chunks.values()){if(c.generated){this.applyEdits(c);c.markDirty();this.pending.add(this.key(c.cx,c.cz));}}}
}