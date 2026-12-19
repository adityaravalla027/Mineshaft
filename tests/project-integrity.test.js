import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const projectRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const srcRoot = path.join(projectRoot, 'src');

function collectFiles(directory, accept) {
  const found = [];
  for (const entry of fs.readdirSync(directory, { withFileTypes: true })) {
    const fullPath = path.join(directory, entry.name);
    if (entry.isDirectory()) found.push(...collectFiles(fullPath, accept));
    else if (accept(fullPath)) found.push(fullPath);
  }
  return found;
}

const sourceFiles = collectFiles(srcRoot, file => file.endsWith('.js'));
const sourceText = new Map(sourceFiles.map(file => [file, fs.readFileSync(file, 'utf8')]));

function resolvesLocalImport(importer, specifier) {
  const resolved = path.resolve(path.dirname(importer), specifier);
  if (fs.existsSync(resolved) && fs.statSync(resolved).isFile()) return true;
  return ['.js', '.mjs', '.json', '.css'].some(extension =>
    fs.existsSync(`${resolved}${extension}`) && fs.statSync(`${resolved}${extension}`).isFile());
}

test('every relative JS/CSS import resolves to a real project file', () => {
  const missing = [];
  const importPattern = /(?:from\s*|import\s*)["'](\.[^"']+)["']/g;
  for (const [file, text] of sourceText) {
    for (const match of text.matchAll(importPattern)) {
      if (!resolvesLocalImport(file, match[1])) {
        missing.push(`${path.relative(projectRoot, file)} -> ${match[1]}`);
      }
    }
  }
  assert.deepEqual(missing, []);
});

test('all DOM IDs queried by JavaScript exist statically or are created dynamically', () => {
  const html = fs.readFileSync(path.join(projectRoot, 'index.html'), 'utf8');
  const knownIds = new Set([...html.matchAll(/\bid=["']([^"']+)["']/g)].map(match => match[1]));
  for (const text of sourceText.values()) {
    for (const match of text.matchAll(/\.id\s*=\s*["']([^"']+)["']/g)) knownIds.add(match[1]);
    for (const match of text.matchAll(/\bid=["']([^"']+)["']/g)) knownIds.add(match[1]);
  }
  const missing = [];
  for (const [file, text] of sourceText) {
    const selectorPattern = /(?:document\.querySelector(?:All)?\(|\$\()\s*["']([^"']+)["']\s*\)/g;
    for (const match of text.matchAll(selectorPattern)) {
      for (const idMatch of match[1].matchAll(/#([\w-]+)/g)) {
        if (!knownIds.has(idMatch[1])) missing.push(`${path.relative(projectRoot, file)} -> #${idMatch[1]}`);
      }
    }
  }
  assert.deepEqual(missing, []);
});

test('gameplay modules do not reach into concrete renderer chunk or generator internals', () => {
  const gameplayPaths = [
    'src/main.js',
    'src/player/player.js',
    'src/entities/life.js',
    'src/world/structures.js',
  ];
  const violations = [];
  for (const relativePath of gameplayPaths) {
    const text = fs.readFileSync(path.join(projectRoot, relativePath), 'utf8');
    if (/\bworld\.(?:chunks|generator|scene|material|atlas)\b/.test(text)) {
      violations.push(relativePath);
    }
  }
  assert.deepEqual(violations, []);
});

test('HTML boots the single Vite entry point and that entry point imports the project stylesheet', () => {
  const html = fs.readFileSync(path.join(projectRoot, 'index.html'), 'utf8');
  const main = sourceText.get(path.join(srcRoot, 'main.js'));
  assert.match(html, /<script\s+type=["']module["']\s+src=["']\/src\/main\.js["']/);
  assert.match(main, /import\s+["']\.\/style\.css["']/);
});

test('chunk generation is staged instead of performed in the constructor', () => {
  const chunk = fs.readFileSync(path.join(srcRoot, 'world/chunk.js'), 'utf8');
  const constructor = chunk.match(/constructor\s*\(world\s*,\s*cx\s*,\s*cz\)\s*\{([\s\S]*?)\n  \}/)?.[1] || '';
  assert.match(constructor, /generationStage\s*=\s*['"]terrain['"]/);
  assert.doesNotMatch(constructor, /this\.(?:generate|decorate)\s*\(/);
  assert.match(chunk, /stepGeneration\(columnBudget\s*=\s*4\)/);
});

test('world reads queued edits without exposing ungenerated empty chunk buffers', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /if\(chunk\?\.generated\)return chunk\.getLocal/);
  assert.match(world, /if\(this\.edits\.has\(key\)\)return this\.edits\.get\(key\)/);
  assert.match(world, /return this\.getTerrainColumn\(x,z\)\[y\]/);
  assert.match(world, /if\(c\.generated\)c\.setLocal/);
});


test('active render loop advances generation and incremental meshing with a time budget', () => {
  const main = fs.readFileSync(path.join(srcRoot, 'main.js'), 'utf8');
  const config = fs.readFileSync(path.join(srcRoot, 'core/config.js'), 'utf8');
  assert.match(main, /world\.updateStreaming\(player\.position\.x,player\.position\.z,CONFIG\.CHUNK_MESH_BUDGET_MS\)/);
  assert.match(config, /CHUNK_MESH_BUDGET_MS:\s*2/);
  assert.doesNotMatch(main, /streamTimer/);
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /stepRebuild\(slices\)/);
  assert.match(world, /runRoundRobinBudget\(this\.meshTaskOrder/);
});

test('world mutation and save restoration import the authoritative block registry', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /import\s*\{[^}]*\bBLOCK_BY_ID\b[^}]*\}\s*from\s*['"]\.\.\/core\/config\.js['"]/);
  assert.match(world, /!BLOCK_BY_ID\[id\]/);
});

test('main game systems share one fixed-step simulation clock', () => {
  const main = fs.readFileSync(path.join(srcRoot, 'main.js'), 'utf8');
  assert.match(main, /new FixedStepClock\(/);
  assert.match(main, /simulationClock\.advance\(dt,simulateGameTick\)/);
  const tick = main.match(/function simulateGameTick\(stepSeconds\)\s*\{([\s\S]*?)\n\}/)?.[1] || '';
  for (const call of ['player.advanceFixedTick()', 'updateMining()', 'dayNight(stepSeconds)', 'life.update(stepSeconds', 'survival.update(stepSeconds']) {
    assert.ok(tick.includes(call), `missing fixed-step system call: ${call}`);
  }
  assert.doesNotMatch(main, /player\.update\(dt\)/);
});

test('player camera interpolation is presentation-only and touch jump is queued', () => {
  const player = fs.readFileSync(path.join(srcRoot, 'player/player.js'), 'utf8');
  assert.match(player, /advanceFixedTick\(\)/);
  assert.match(player, /render\(alpha\s*=\s*1\)/);
  assert.match(player, /this\.jumpRequested\s*=\s*true/);
  assert.match(player, /this\.jumpRequested\s*=\s*false/);
});

test('NPC simulation state is separated from interpolated render transforms', () => {
  const life = fs.readFileSync(path.join(srcRoot, 'entities/life.js'), 'utf8');
  const update = life.match(/update\(dt,player,isNight\)\s*\{([\s\S]*?)\n  \}/)?.[1] || '';
  const render = life.match(/render\(alpha=1\)\s*\{([^}]+)\}/)?.[1] || '';
  assert.match(update, /a\.previousPosition\.copy\(a\.simPosition\)/);
  assert.match(update, /a\.simPosition\.x\s*[+]?=/);
  assert.doesNotMatch(update, /a\.group\.position/);
  assert.match(render, /group\.position\.lerpVectors/);
  const main = fs.readFileSync(path.join(srcRoot, 'main.js'), 'utf8');
  assert.match(main, /life\.render\(simulationClock\.alpha\)/);
});

test('NPC randomness is derived from the world seed rather than Math.random', () => {
  const life = fs.readFileSync(path.join(srcRoot, 'entities/life.js'), 'utf8');
  assert.match(life, /createSeededRandom\(/);
  assert.match(life, /world\.seed/);
  assert.doesNotMatch(life, /Math\.random\(/);
});

test('player collision delegates to the shared per-block shape registry', () => {
  const player = fs.readFileSync(path.join(srcRoot, 'player/player.js'), 'utf8');
  assert.match(player, /intersectsBlockCollision\(aabb,\s*blockId,\s*bx,\s*by,\s*bz,\s*epsilon\)/);
  assert.doesNotMatch(player, /if\(block\?\.solid\)return true/);
});


test('NPC ground height follows the collision-shape surface rather than assuming unit cubes', () => {
  const life = fs.readFileSync(path.join(srcRoot, 'entities/life.js'), 'utf8');
  assert.match(life, /this\.world\.getCollisionSurface\(x,z,maxY\)/);
  assert.match(life, /a\.simPosition\.y\+1/);
  assert.doesNotMatch(life, /for\(let y=CONFIG\.WORLD_HEIGHT-1;y>=0;y--\)/);
});


test('world-port contract exposes a synchronous collision-surface query for entity grounding', () => {
  const port = fs.readFileSync(path.join(srcRoot, 'engine/world-port.js'), 'utf8');
  assert.match(port, /maati\.world-port\/5/);
  assert.match(port, /collisionSurface: 'synchronous'/);
  assert.match(port, /'getCollisionSurface'/);
});


test('world caches full collision columns and invalidates them after edits or generation', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /new CollisionColumnCache\(CONFIG\.COLLISION_COLUMN_CACHE_MAX_ENTRIES\)/);
  assert.match(world, /collisionColumnCache\.getOrCreate/);
  assert.match(world, /collisionColumnCache\.invalidate\(x,z\)/);
  assert.match(world, /collisionColumnCache\.clear\(\)/);
  assert.match(world, /new Map\(\)/);
  assert.match(world, /getTerrainColumn\(bx,bz\)/);
  assert.match(world, /terrainColumnCache\.size>CONFIG\.TERRAIN_COLUMN_CACHE_MAX_ENTRIES/);
});


test('collision surfaces are validated against their requested X/Z block column', () => {
  const port = fs.readFileSync(path.join(srcRoot, 'engine/world-port.js'), 'utf8');
  assert.match(port, /validateCollisionSurface/);
  assert.match(port, /surface\.x !== Math\.floor\(x\)/);
  assert.match(port, /surface\.z !== Math\.floor\(z\)/);
  assert.match(port, /surface\.y <= surface\.blockY/);
});


test('procedural getBlock reads use a bounded per-column terrain cache', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /getTerrainColumn\(bx,bz\)/);
  assert.match(world, /height=this\.generator\.heightAt\(bx,bz\),biome=this\.generator\.biomeAt\(bx,bz\)/);
  assert.match(world, /if\(this\.edits\.has\(key\)\)return this\.edits\.get\(key\)/);
  assert.match(world, /return this\.getTerrainColumn\(x,z\)\[y\]/);
});


test('survival fall tracking uses the three-block baseline and resets state on respawn', () => {
  const survival = fs.readFileSync(path.join(srcRoot, 'systems/survival.js'), 'utf8');
  assert.match(survival, /this\.fallDistance>3/);
  assert.match(survival, /Math\.floor\(this\.fallDistance-3\)/);
  assert.match(survival, /player\.resetRenderInterpolation\?\.\(\)/);
  assert.match(survival, /this\.lastY=player\.position\.y/);
});


test('world collision surface selects the maximum covering shape top at the exact sample point', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /getCollisionShapeTopAtPoint\(getBlockCollisionShapes\(blockId\),localX,localZ\)/);
});

test('generation task priority is cached and rebuilt only after queue or player-chunk changes', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /generationTaskOrder=\[\]/);
  assert.match(world, /generationOrderDirty=true/);
  assert.match(world, /if\(this\.generationOrderDirty\|\|this\.priorityChunkX!==pcx\|\|this\.priorityChunkZ!==pcz\)/);
  assert.match(world, /this\.generationTaskOrder\.sort\(/);
  assert.match(world, /runRoundRobinBudget\(this\.generationTaskOrder/);
  assert.doesNotMatch(world, /const tasks=\[\.\.\.this\.generationPending\][\s\S]*?tasks\.sort\(/);
});


test('world collision support iterates cached collision-bearing Y levels instead of scanning every voxel row', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /getCollisionLevels\(column\)/);
  assert.doesNotMatch(world, /for\(let y=CONFIG\.WORLD_HEIGHT-1;y>=0;y--\)\{[\s\S]{0,160}getCollisionShapeTopAtPoint/);
});


test('NPC terrain fallback cannot move an actor upward without a collision surface', () => {
  const life = fs.readFileSync(path.join(srcRoot, 'entities/life.js'), 'utf8');
  const shapes = fs.readFileSync(path.join(srcRoot, 'engine/collision-shapes.js'), 'utf8');
  assert.match(life, /resolveGroundFallback\(terrain,maxY,currentY\)/);
  assert.match(shapes, /terrainSurfaceY <= maxSupportY \+ 1e-6 \? terrainSurfaceY : currentY/);
  assert.doesNotMatch(life, /Math\.min\(terrain,maxY\)/);
});


test('player horizontal collision attempts shape-aware step-up only while grounded', () => {
  const player = fs.readFileSync(path.join(srcRoot, 'player/player.js'), 'utf8');
  assert.match(player, /tryStepUp\(targetX, targetZ\)/);
  assert.match(player, /getStepFootSamples\(targetX, targetZ\)/);
  assert.match(player, /this\.world\.getCollisionSurface\(x, z, ceiling\)/);
  assert.match(player, /if \(axis !== 'y'\)/);
  assert.match(player, /if \(!this\.grounded \|\| typeof this\.world\.getCollisionSurface/);
  assert.match(player, /collidesAt\(targetX, stepY, targetZ\)/);
});


test('world edit restoration invalidates active mesh revisions through the chunk API', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  assert.match(world, /restoreEdits\([\s\S]*?this\.applyEdits\(c\);c\.markDirty\(\)/);
  assert.doesNotMatch(world, /this\.applyEdits\(c\);c\.dirty=true/);
});


test('voxel targeting is authoritative and independent of renderer meshes', () => {
  const world = fs.readFileSync(path.join(srcRoot, 'world/world.js'), 'utf8');
  const raycast = fs.readFileSync(path.join(srcRoot, 'engine/voxel-raycast.js'), 'utf8');
  assert.match(world, /import\s*\{\s*raycastVoxels\s*\}\s*from\s*['"]\.\.\/engine\/voxel-raycast\.js['"]/);
  assert.match(world, /return\s+raycastVoxels\(/);
  assert.match(world, /getBlock:\s*\(x,y,z\)=>this\.getBlock\(x,y,z\)/);
  assert.doesNotMatch(world, /new\s+THREE\.Raycaster|intersectObjects\(/);
  assert.match(raycast, /Amanatides.?Woo DDA/);
  assert.match(world, /getSelectionShapes:id=>getBlockSelectionShapes\(id\)/);
  assert.match(raycast, /intersectShapes\(/);
});


test('mining damage is applied as per-tick work on the shared simulation clock', () => {
  const mining = fs.readFileSync(path.join(srcRoot, 'systems/mining.js'), 'utf8');
  const main = fs.readFileSync(path.join(srcRoot, 'main.js'), 'utf8');
  assert.match(mining, /speed\s*\/\s*\(block\.hardness\s*\*\s*breakFactor\s*\*\s*TICK_RATE\)/);
  assert.match(mining, /currentWork\s*\+\s*profile\.damagePerTick/);
  assert.match(main, /advanceMiningWork\(miningWork,profile\)/);
  assert.match(main, /updateMining\(\)/);
  assert.doesNotMatch(main, /updateMining\(stepSeconds\)/);
});

test('manual, autosave and lifecycle persistence share one serialized latest-snapshot writer', () => {
  const main = fs.readFileSync(path.join(srcRoot, 'main.js'), 'utf8');
  assert.match(main, /import\s*\{\s*LatestSaveQueue\s*\}\s*from\s*['"]\.\/persistence\/save-queue\.js['"]/);
  assert.match(main, /new LatestSaveQueue\(saveWorld\)/);
  assert.match(main, /saveQueue\.request\(saveData\(\)\)/);
  assert.match(main, /addEventListener\('pagehide',requestLifecycleSave\)/);
  assert.match(main, /visibilitychange/);
  assert.doesNotMatch(main, /await saveWorld\(saveData\(\)\)/);
});

test('0.6.24 frontier artwork and interface are wired into the responsive offline shell', () => {
  const html = fs.readFileSync(path.join(projectRoot, 'index.html'), 'utf8');
  const css = fs.readFileSync(path.join(srcRoot, 'style.css'), 'utf8');
  const serviceWorker = fs.readFileSync(path.join(projectRoot, 'public/sw.js'), 'utf8');
  const artwork = path.join(projectRoot, 'public/art/mineshaft-frontier.svg');
  assert.ok(fs.existsSync(artwork), 'the original frontier artwork must exist in public assets');
  const svg = fs.readFileSync(artwork, 'utf8');
  assert.ok(svg.includes('<svg') && svg.includes('viewBox="0 0 1600 900"'));
  assert.ok(svg.includes('role="img"'));
  assert.ok(css.includes('#start-screen') && css.includes('mineshaft-frontier.svg'));
  for (const selector of ['.survival-hud', '#hotbar', '#inventory-panel', '#pause-panel', '#touch-controls']) {
    assert.ok(css.includes(selector), `missing styled interface region: ${selector}`);
  }
  assert.ok(serviceWorker.includes("APP_VERSION = '0.6.24'"));
  assert.ok(serviceWorker.includes('art/mineshaft-frontier.svg'));
  assert.ok(serviceWorker.includes('`${BASE_PATH}art/`'));
  assert.ok(html.includes('<title>Mineshaft — Living Worlds</title>'));
});


test('web and Android launcher identity stays synchronized across source assets and manifests', () => {
  const sourceIcon = fs.readFileSync(path.join(projectRoot, 'assets/icon-only.svg'), 'utf8');
  const webIcon = fs.readFileSync(path.join(projectRoot, 'public/icons/mineshaft.svg'), 'utf8');
  const manifest = JSON.parse(fs.readFileSync(path.join(projectRoot, 'public/manifest.webmanifest'), 'utf8'));
  const capacitor = JSON.parse(fs.readFileSync(path.join(projectRoot, 'capacitor.config.json'), 'utf8'));
  const html = fs.readFileSync(path.join(projectRoot, 'index.html'), 'utf8');
  assert.equal(webIcon, sourceIcon, 'PWA icon must match the Android source icon');
  assert.equal(manifest.theme_color, '#10221c');
  assert.equal(manifest.background_color, '#10221c');
  assert.equal(capacitor.backgroundColor, '#10221c');
  assert.ok(html.includes('content="#10221c"'), 'browser theme color must match the app shell');
  assert.ok(sourceIcon.includes('viewBox="0 0 512 512"'));
});
