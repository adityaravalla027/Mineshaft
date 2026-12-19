import { BLOCKS } from '../core/config.js';
const id=k=>BLOCKS[k].id;
function box(world,x,y,z,w,h,d,block, hollow=false){for(let dx=0;dx<w;dx++)for(let dy=0;dy<h;dy++)for(let dz=0;dz<d;dz++){if(hollow&&dx>0&&dx<w-1&&dz>0&&dz<d-1&&dy>0&&dy<h-1)continue;world.setBlock(x+dx,y+dy,z+dz,id(block));}}
function hut(world,x,z,baseY,seedOffset=0){
  const w=7,d=7,h=4;
  for(let dx=-1;dx<=w;dx++)for(let dz=-1;dz<=d;dz++)world.setBlock(x+dx,baseY-1,z+dz,id('COBBLESTONE'));
  box(world,x,baseY,z,w,h,d,'PLANKS',true);
  for(let dy=0;dy<3;dy++){world.setBlock(x+3,baseY+dy,z,id('AIR'));}
  for(const dx of [1,5])world.setBlock(x+dx,baseY+2,z,id('AIR'));
  for(let layer=0;layer<4;layer++)for(let dx=layer;dx<w-layer;dx++)for(let dz=layer;dz<d-layer;dz++){
    world.setBlock(x+dx,baseY+h+layer,z+dz,id('HAY'));
  }
  for(const [dx,dz] of [[0,0],[w-1,0],[0,d-1],[w-1,d-1]])for(let dy=0;dy<h;dy++)world.setBlock(x+dx,baseY+dy,z+dz,id('WOOD'));
}
export function buildStarterSettlement(world){
  const cx=12,cz=10,base=world.getSurfaceHeight(cx,cz)+1;
  // A flattened village clearing with a packed-earth path and three homesteads.
  for(let x=-8;x<=16;x++)for(let z=-8;z<=16;z++){
    const wx=cx+x,wz=cz+z,top=world.getSurfaceHeight(wx,wz);
    if(top>base-1){for(let y=base;y<=top;y++)world.setBlock(wx,y,wz,id('AIR'));}
    else if(top<base-1){for(let y=top+1;y<base;y++)world.setBlock(wx,y,wz,id('DIRT'));}
    world.setBlock(wx,base-1,wz,id('DIRT'));
    for(let y=base;y<base+9;y++)world.setBlock(wx,y,wz,id('AIR'));
  }
  for(let x=-3;x<=15;x++)for(let z=-1;z<=1;z++)world.setBlock(cx+x,base-1,cz+z,id('DIRT'));
  hut(world,cx-5,cz-5,base,1);hut(world,cx+6,cz-4,base,2);hut(world,cx+1,cz+7,base,3);
  world.setBlock(cx-2,base,cz-3,id('CRAFTING_TABLE'));world.setBlock(cx+8,base,cz-2,id('FURNACE'));
  // Community well.
  for(let a=0;a<8;a++){const angle=a*Math.PI/4;world.setBlock(cx+Math.round(Math.cos(angle)*2),base-1,cz+Math.round(Math.sin(angle)*2),id('COBBLESTONE'));}
  world.setBlock(cx,base,cz,id('WATER'));
  // Rice plots and irrigation channels.
  for(let x=10;x<17;x++)for(let z=16;z<22;z++){world.setBlock(x,base-1,z,id('FARMLAND'));if((x+z)%4===0)world.setBlock(x,base,z,id('WHEAT_CROP'));}
  world.setBlock(9,base-1,18,id('WATER'));world.setBlock(9,base-1,19,id('WATER'));world.setBlock(9,base-1,20,id('WATER'));
  return {x:cx,z:cz,y:base};
}