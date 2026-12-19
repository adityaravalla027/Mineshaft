import * as THREE from 'three';
import { CONFIG, BLOCKS, BLOCK_BY_ID } from './core/config.js';
import { VoxelWorld } from './world/world.js';
import { createLegacyWorldPort } from './engine/world-port.js';
import { PlayerController } from './player/player.js';
import { HUD, makeInventory } from './ui/hud.js';
import { loadWorld, saveWorld } from './persistence/save.js';
import { LatestSaveQueue } from './persistence/save-queue.js';
import { buildStarterSettlement } from './world/structures.js';
import { LifeSimulation } from './entities/life.js';
import { SurvivalSystem } from './systems/survival.js';
import { advanceMiningWork, getMiningProfile, getSelectedWeaponDamage } from './systems/mining.js';
import { craft } from './systems/crafting.js';
import { FarmingSystem } from './systems/farming.js';
import { FixedStepClock } from './engine/fixed-step-clock.js';
import './style.css';

const $=s=>document.querySelector(s);
const root=$('#game');
const scene=new THREE.Scene();scene.background=new THREE.Color(0x9bc9e4);scene.fog=new THREE.Fog(0x9bc9e4,72,165);
const camera=new THREE.PerspectiveCamera(76,innerWidth/innerHeight,.08,180);
const renderer=new THREE.WebGLRenderer({antialias:false,powerPreference:'high-performance'});renderer.setPixelRatio(Math.min(devicePixelRatio,1.15));renderer.setSize(innerWidth,innerHeight);renderer.shadowMap.enabled=false;renderer.outputColorSpace=THREE.SRGBColorSpace;root.append(renderer.domElement);
scene.add(new THREE.HemisphereLight(0xcce8ff,0x596443,1.35));
const sun=new THREE.DirectionalLight(0xffefce,1.8);sun.position.set(-55,85,35);sun.castShadow=false;scene.add(sun);
const skyDome=new THREE.Mesh(new THREE.SphereGeometry(230,24,16),new THREE.MeshBasicMaterial({color:0x9bc9e4,side:THREE.BackSide}));scene.add(skyDome);
const inventory=makeInventory(),hud=new HUD(inventory),survival=new SurvivalSystem(),farming=new FarmingSystem();
let seed=Math.floor(Math.random()*0xffffffff),day=1,minutes=480,saveTimer=0,world,player,life,paused=false,started=false,settlement;
let miningHeld=false,miningKey='',miningProgress=0,miningWork=0,miningHit=null;
const simulationClock=new FixedStepClock({stepSeconds:CONFIG.FIXED_STEP,maxFrameSeconds:CONFIG.MAX_SIMULATION_FRAME_SECONDS,maxStepsPerFrame:CONFIG.MAX_SIMULATION_STEPS_PER_FRAME});
const saveQueue=new LatestSaveQueue(saveWorld);
function makeWorld(s,createSettlement=false){seed=s>>>0;const legacyWorld=new VoxelWorld(scene,seed);world=createLegacyWorldPort(legacyWorld);settlement=createSettlement?buildStarterSettlement(world):{x:12,z:10,y:world.getSurfaceHeight(12,10)+1};const spawnX=settlement.x+4.5,spawnZ=settlement.z+0.5;world.loadAround(spawnX,spawnZ);player=new PlayerController(camera,world);player.position.set(spawnX,settlement.y,spawnZ);player.lastSafe.copy(player.position);player.resetRenderInterpolation();life=new LifeSimulation(scene,world,settlement);}
function saveData(){return {version:5,seed,day,minutes,farming:farming.serialize(),player:{position:player.position.toArray(),yaw:player.yaw,pitch:player.pitch,health:player.health,food:player.food},edits:world.serializeEdits(),inventory:inventory.serialize(),survival:{deaths:survival.deaths}};}
async function save(){if(!world||!player)return false;const ok=await saveQueue.request(saveData());const badge=$('#save-indicator');badge.textContent=ok?'SAVED':'SAVE FAILED';badge.classList.toggle('error',!ok);setTimeout(()=>{badge.textContent='SAVE WORLD';badge.classList.remove('error');},1800);return ok;}
function requestLifecycleSave(){if(world&&player)saveQueue.request(saveData());}
addEventListener('pagehide',requestLifecycleSave);
document.addEventListener('visibilitychange',()=>{if(document.visibilityState==='hidden')requestLifecycleSave();});
async function boot(){const saved=await loadWorld();if(saved){makeWorld(saved.seed,(saved.version||1)<2);day=saved.day||1;minutes=saved.minutes||480;world.restoreEdits(saved.edits);farming.restore(saved.farming);if(saved.player){player.position.fromArray(saved.player.position);if(Math.abs(player.position.x)<1&&Math.abs(player.position.z)<1){player.position.set(settlement.x+4.5,settlement.y,settlement.z+0.5);}player.lastSafe.copy(player.position);player.resetRenderInterpolation();player.yaw=saved.player.yaw||0;player.pitch=saved.player.pitch||0;player.health=saved.player.health??100;player.food=saved.player.food??100;}inventory.restore(saved.inventory);survival.deaths=saved.survival?.deaths||0;hud.renderHotbar();hud.toast('Your world has been restored.');}else{makeWorld(seed,true);hud.toast('A new frontier awaits. Find the village smoke.');}hud.setClock(day,minutes);}
function nearBlock(blockId,radius=4){const p=player.position;for(let x=Math.floor(p.x-radius);x<=Math.floor(p.x+radius);x++)for(let y=Math.floor(p.y-2);y<=Math.floor(p.y+2);y++)for(let z=Math.floor(p.z-radius);z<=Math.floor(p.z+radius);z++)if(world.getBlock(x,y,z)===blockId)return true;return false;}
function craftItem(recipeId){const result=craft(inventory,recipeId,{nearCraftingTable:nearBlock(BLOCKS.CRAFTING_TABLE.id),nearFurnace:nearBlock(BLOCKS.FURNACE.id)});if(!result.ok){hud.toast(result.reason);return;}hud.renderHotbar();hud.renderInventory();hud.renderCrafting();hud.toast(`Crafted ${result.recipe.name}`);}
function beginMining(){miningHeld=true;miningProgress=0;miningWork=0;miningKey='';}
function stopMining(){miningHeld=false;miningProgress=0;miningWork=0;miningKey='';miningHit=null;$('#mine-progress').classList.add('hidden');$('#mine-progress-fill').style.width='0%';}
function updateMining(){
  if(!miningHeld||!started||paused||!$('#inventory-panel').classList.contains('hidden'))return;
  const hit=player.target();
  if(!hit){miningProgress=0;miningWork=0;miningKey='';$('#mine-progress').classList.add('hidden');return;}
  const def=BLOCK_BY_ID[hit.id];
  if(!def||!def.drops||!Number.isFinite(def.hardness)){miningProgress=0;miningWork=0;miningKey='';$('#mine-progress').classList.add('hidden');return;}
  const key=`${hit.x},${hit.y},${hit.z},${hit.id}`;
  if(key!==miningKey){miningKey=key;miningProgress=0;miningWork=0;miningHit=hit;}
  const profile=getMiningProfile(def,hud.selectedItem()?.key);
  const harvest=profile.canHarvest;
  // One fixed simulation tick contributes the current tool's block damage.
  // Accumulated work survives a tool switch but resets when the target changes.
  miningWork=advanceMiningWork(miningWork,profile);
  miningProgress=miningWork;
  $('#mine-progress').classList.remove('hidden');$('#mine-progress-fill').style.width=`${miningProgress*100}%`;
  if(miningProgress>=1){
    const broken=world.breakBlock(hit.x,hit.y,hit.z);
    if(broken&&harvest){const stage=FarmingSystem.stage(broken);if(stage!==null){inventory.add('WHEAT_SEEDS',stage===4?2:1);if(stage===4)inventory.add('WHEAT',1);}else{const drop=BLOCK_BY_ID[broken].drops;if(drop)inventory.add(drop,1);}}
    const usedTool=hud.selectedItem();
    const wear=broken&&usedTool?.maxDurability?inventory.damageItem(usedTool.key):null;
    hud.renderHotbar();hud.renderInventory();
    if(wear?.broken)hud.toast(`${usedTool.name} broke. Craft another at your crafting table.`);
    else if(broken&&harvest)hud.toast(`+1 ${BLOCK_BY_ID[broken].name}`);
    else if(broken)hud.toast('This block requires a suitable tool to drop its resource.');
    miningProgress=0;miningWork=0;miningKey='';$('#mine-progress').classList.add('hidden');$('#mine-progress-fill').style.width='0%';
  }
}
function place(){const hit=player.target();if(!hit)return;const x=hit.x+Math.round(hit.normal.x),y=hit.y+Math.round(hit.normal.y),z=hit.z+Math.round(hit.normal.z),item=hud.selectedItem();if(!item||item.count<1){hud.toast('That hotbar slot is empty.');return;}
  if(item.key.endsWith('_HOE')&&[BLOCKS.GRASS.id,BLOCKS.DIRT.id].includes(hit.id)){world.setBlock(hit.x,hit.y,hit.z,BLOCKS.FARMLAND.id);const wear=inventory.damageItem(item.key);hud.renderHotbar();hud.renderInventory();hud.toast(wear.broken?'Your hoe broke.':'Soil tilled. Plant wheat seeds on watered farmland.');return;}
  if(item.key==='WHEAT_SEEDS'&&world.getBlock(hit.x,hit.y,hit.z)===BLOCKS.FARMLAND.id&&world.getBlock(hit.x,hit.y+1,hit.z)===BLOCKS.AIR.id){world.setBlock(hit.x,hit.y+1,hit.z,BLOCKS.WHEAT_CROP.id);inventory.take('WHEAT_SEEDS',1);hud.renderHotbar();hud.renderInventory();hud.toast('Wheat planted. Keep farmland near water.');return;}
  const block=BLOCKS[item.key];if(!block){hud.toast('That item cannot be placed here.');return;}if(world.getBlock(x,y,z)!==0){hud.toast('There is already a block there.');return;}const px=player.position.x,pz=player.position.z,py=player.position.y;if(Math.abs(x+.5-px)<.8&&Math.abs(z+.5-pz)<.8&&y<py+1.8&&y+1>py){hud.toast('You cannot place a block inside yourself.');return;}world.setBlock(x,y,z,block.id);inventory.take(item.key,1);hud.renderHotbar();}
function interact(){const line=life.interact(player);hud.toast(line||'No one is close enough to talk.');}
function attack(){const selected=hud.selectedItem(),result=life.damageNearest(player,getSelectedWeaponDamage(selected?.key));const wear=result?.hit&&selected?.key?.endsWith('_SWORD')?inventory.damageItem(selected.key):null;if(wear?.damaged)hud.renderHotbar();if(result?.drop){inventory.add(result.drop,1);hud.renderHotbar();hud.renderInventory();hud.toast(wear?.broken?`${selected.name} broke. Gathered ${result.drop.replaceAll('_',' ').toLowerCase()}.`:`Gathered ${result.drop.replaceAll('_',' ').toLowerCase()}`);}else if(result?.hit)hud.toast(wear?.broken?`${selected.name} broke.`:'You struck the creature.');else hud.toast('Nothing nearby to strike.');}
function eat(){for(const key of ['COOKED_MEAT','RAW_MEAT','WHEAT'])if(survival.eat(inventory,player,key)){hud.renderInventory();hud.toast(`Ate ${key.replaceAll('_',' ').toLowerCase()}`);return;}hud.toast('No food in your pack.');}
renderer.domElement.addEventListener('pointerdown',e=>{if(e.pointerType==='touch')return;if(!started||paused||!$('#inventory-panel').classList.contains('hidden'))return;if(e.button===0)beginMining();if(e.button===2)place();});addEventListener('pointerup',e=>{if(e.pointerType!=='touch'&&e.button===0)stopMining();});renderer.domElement.addEventListener('contextmenu',e=>e.preventDefault());
addEventListener('keydown',e=>{if(e.code.startsWith('Digit')){const n=Number(e.code.slice(5))-1;if(n>=0&&n<9)hud.select(n);}if(e.code==='KeyE'&&started){if($('#inventory-panel').classList.contains('hidden'))hud.openInventory(craftItem);else hud.closeInventory();}if(e.code==='KeyQ'&&started)interact();if(e.code==='KeyR'&&started)attack();if(e.code==='KeyF'&&started)eat();if(e.code==='Escape'&&started){if(!$('#inventory-panel').classList.contains('hidden'))hud.closeInventory();else if(paused){hud.resume();paused=false;}else{hud.pause();paused=true;}}});
$('#inventory-close').onclick=()=>hud.closeInventory();$('#resume').onclick=()=>{paused=false;hud.resume();};$('#save-now').onclick=save;$('#save-indicator').onclick=save;
function bindTouch(){const pad=$('#move-pad'),nub=$('#move-nub');let active=false;const move=e=>{const r=pad.getBoundingClientRect();let x=e.clientX-r.left-r.width/2,y=e.clientY-r.top-r.height/2,l=Math.hypot(x,y),max=43;if(l>max){x=x/l*max;y=y/l*max;}player.setTouch(x/max,-y/max);nub.style.transform=`translate(${x}px,${y}px)`;};pad.addEventListener('pointerdown',e=>{active=true;pad.setPointerCapture(e.pointerId);move(e);});pad.addEventListener('pointermove',e=>{if(active)move(e);});for(const ev of ['pointerup','pointercancel'])pad.addEventListener(ev,()=>{active=false;player.setTouch(0,0);nub.style.transform='translate(0,0)';});$('#touch-jump').onclick=()=>player.jump();const mineButton=$('#touch-mine');mineButton.addEventListener('pointerdown',e=>{e.preventDefault();beginMining();mineButton.setPointerCapture(e.pointerId);});for(const ev of ['pointerup','pointercancel','lostpointercapture'])mineButton.addEventListener(ev,stopMining);$('#touch-place').onclick=place;$('#touch-talk').onclick=interact;$('#touch-eat').onclick=eat;$('#touch-attack').onclick=attack;$('#touch-inventory').onclick=()=>hud.openInventory(craftItem);let lookId=null,last=null;renderer.domElement.addEventListener('pointerdown',e=>{if(e.pointerType==='touch'&&e.clientX>innerWidth*.34){lookId=e.pointerId;last={x:e.clientX,y:e.clientY};renderer.domElement.setPointerCapture(e.pointerId);}});renderer.domElement.addEventListener('pointermove',e=>{if(e.pointerId===lookId&&last){player.yaw-=(e.clientX-last.x)*.006;player.pitch=Math.max(-1.5,Math.min(1.5,player.pitch-(e.clientY-last.y)*.006));last={x:e.clientX,y:e.clientY};}});for(const ev of ['pointerup','pointercancel'])renderer.domElement.addEventListener(ev,e=>{if(e.pointerId===lookId){lookId=null;last=null;}});}
function dayNight(dt){minutes+=dt*2.5;if(minutes>=1440){minutes-=1440;day++;}const a=minutes/1440*Math.PI*2,sunAngle=a-Math.PI/2,sunHeight=Math.sin(sunAngle),light=Math.max(.08,sunHeight*1.35+.2);sun.position.set(Math.cos(sunAngle)*80,sunHeight*85,25);sun.intensity=light;const daylight=THREE.MathUtils.clamp((sunHeight+.12)*1.35,.04,1);const sky=new THREE.Color(0x17283d).lerp(new THREE.Color(0x9bc9e4),daylight);scene.background.copy(sky);skyDome.material.color.copy(sky);scene.fog.color.copy(sky);hud.setClock(day,minutes);return minutes<360||minutes>1120;}
function simulateGameTick(stepSeconds){
  player.advanceFixedTick();
  // Keep interaction rays in sync with the latest authoritative player state.
  player.render(1);
  updateMining();
  farming.update(world,player.position.x,player.position.z,stepSeconds);
  const night=dayNight(stepSeconds);
  life.update(stepSeconds,player,night);
  const msg=survival.update(stepSeconds,player,{sprinting:player.readInput().sprinting});
  if(msg)hud.toast(msg);
  saveTimer+=stepSeconds*1000;
  if(saveTimer>=CONFIG.SAVE_INTERVAL){saveTimer-=CONFIG.SAVE_INTERVAL;save();}
}
let last=performance.now();function loop(now){
  requestAnimationFrame(loop);
  const dt=Math.max(0,(now-last)/1000);last=now;
  if(started&&!paused){
    simulationClock.advance(dt,simulateGameTick);
    player.render(simulationClock.alpha);
    life.render(simulationClock.alpha);
    world.updateStreaming(player.position.x,player.position.z,CONFIG.CHUNK_MESH_BUDGET_MS);
    hud.updateStats(player);
  }
  renderer.render(scene,camera);
}
addEventListener('resize',()=>{camera.aspect=innerWidth/innerHeight;camera.updateProjectionMatrix();renderer.setSize(innerWidth,innerHeight);});addEventListener('beforeunload',()=>{if(started)save();});
const startOverlay=document.createElement('div');startOverlay.id='start-screen';startOverlay.innerHTML=`<div class="start-card"><div class="eyebrow">AN ORIGINAL VOXEL SURVIVAL WORLD</div><h1>MINESHAFT<span>.</span></h1><h2>THE WORLD IS YOURS TO SHAPE.</h2><p>Explore a procedural frontier of monsoon grasslands, deep forests, rugged highlands, caves and hidden resources. Gather, craft, build and survive. A small settlement waits beyond the river.</p><div class="start-meta"><span>SEEDED PROCEDURAL WORLD</span><span>CHUNKED VOXEL TERRAIN</span><span>CRAFTING & SURVIVAL</span><span>LIVING SETTLEMENT</span></div><button id="enter-world">ENTER WORLD</button><small>WASD move · Mouse look · Hold left click to mine · Right click build · E inventory · Q talk · R attack · F eat</small></div>`;document.body.append(startOverlay);
await boot();bindTouch();$('#enter-world').onclick=()=>{started=true;startOverlay.remove();if(!player.isTouch())document.body.requestPointerLock?.();hud.toast('Welcome to the frontier. Find a place to call home.');};requestAnimationFrame(loop);