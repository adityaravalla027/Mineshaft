import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';

const read = path => readFile(new URL(path, import.meta.url), 'utf8');

test('Capacitor Android package identity and web output directory are aligned', async () => {
  const [pkgText, capacitorText] = await Promise.all([
    read('../package.json'),
    read('../capacitor.config.json'),
  ]);
  const pkg = JSON.parse(pkgText);
  const capacitor = JSON.parse(capacitorText);
  assert.equal(pkg.version, '0.6.26');
  assert.equal(pkg.dependencies['@capacitor/core'], '9.2.0');
  assert.equal(pkg.dependencies['@capacitor/android'], '9.2.0');
  assert.equal(pkg.devDependencies['@capacitor/cli'], '9.2.0');
  assert.equal(capacitor.appId, 'com.adityaravalla027.mineshaft');
  assert.equal(capacitor.appName, 'Mineshaft');
  assert.equal(capacitor.webDir, 'dist');
  assert.equal(capacitor.server.androidScheme, 'https');
});

test('Android workflow builds, syncs, packages and uploads an APK', async () => {
  const workflow = await read('../.github/workflows/android-apk.yml');
  assert.match(workflow, /node-version:\s*24/);
  assert.match(workflow, /java-version:\s*["']?21/);
  assert.match(workflow, /npm test/);
  assert.match(workflow, /npm run build/);
  assert.match(workflow, /npx cap add android/);
  assert.match(workflow, /npx cap sync android/);
  assert.match(workflow, /assembleDebug/);
  assert.match(workflow, /actions\/upload-artifact@v4/);
  assert.match(workflow, /app-debug\.apk/);
});

test('PWA and Android shell reference only the checked-in Mineshaft SVG icon', async () => {
  const [html, manifestText, worker, icon] = await Promise.all([
    read('../index.html'),
    read('../public/manifest.webmanifest'),
    read('../public/sw.js'),
    read('../public/icons/mineshaft.svg'),
  ]);
  const manifest = JSON.parse(manifestText);
  assert.match(html, /href=["']\/icons\/mineshaft\.svg["']/);
  assert.equal(manifest.icons.length, 1);
  assert.equal(manifest.icons[0].src, '/icons/mineshaft.svg');
  assert.match(worker, /APP_VERSION = '0\.6\.26'/);
  assert.match(worker, /\.\/icons\/mineshaft\.svg/);
  assert.doesNotMatch(html + manifestText + worker, /maati-(?:192|512)\.png/);
  assert.match(icon, /<svg[\s>]/);
});

test('the texture pack remains part of the offline app shell', async () => {
  const worker = await read('../public/sw.js');
  assert.match(worker, /\.\/textures\/mineshaft-atlas\.svg/);
  assert.match(worker, /\.\/textures\/items\.svg/);
  assert.match(worker, /\.\/textures\/texture-pack\.json/);
  assert.match(worker, /mineshaft-app-shell-/);
  assert.match(worker, /maati-app-shell-/);
});

test('Cloudflare production build uses the same supported Node and dependency install path', async () => {
  const workflow = await read('../.github/workflows/cloudflare-deploy.yml');
  assert.match(workflow, /node-version:\s*24/);
  assert.match(workflow, /npm install --no-audit --no-fund/);
  assert.doesNotMatch(workflow, /npm ci|cache: npm/);
  assert.match(workflow, /npm test/);
  assert.match(workflow, /npm run build/);
  assert.match(workflow, /npx wrangler deploy/);
});

test('the general verification workflow uses the same supported Node major version', async () => {
  const workflow = await read('../.github/workflows/verify.yml');
  assert.match(workflow, /node-version:\s*24/);
  assert.match(workflow, /init.defaultObjectFormat sha256/);
});

test('the local Android debug command creates the native project before syncing', async () => {
  const pkg = JSON.parse(await read('../package.json'));
  assert.match(pkg.scripts['android:debug'], /test -d android \|\| npm run android:init/);
  assert.match(pkg.scripts['android:debug'], /npm run android:sync/);
  assert.match(pkg.scripts['android:debug'], /assembleDebug/);
});

test('Android CI verifies the APK signature and exact app identity before upload', async () => {
  const workflow = await read('../.github/workflows/android-apk.yml');
  assert.match(workflow, /verify --verbose --print-certs/);
  assert.match(workflow, /AAPT=.*\/aapt[\s\S]*dump badging/);
  assert.match(workflow, /com\.adityaravalla027\.mineshaft/);
  assert.match(workflow, /application-label:'Mineshaft'/);
});
