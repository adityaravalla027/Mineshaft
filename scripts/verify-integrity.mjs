import { createHash } from 'node:crypto';
import { readFile } from 'node:fs/promises';
import { resolve, sep } from 'node:path';

const manifestPath = new URL('../integrity/sha256-v0.6.25.json', import.meta.url);
const manifest = JSON.parse(await readFile(manifestPath, 'utf8'));
const root = resolve(new URL('..', import.meta.url).pathname);
const failures = [];

for (const entry of manifest.files) {
  const target = resolve(root, entry.path);
  if (target !== root && !target.startsWith(root + sep)) {
    failures.push(`${entry.path}: path escapes repository root`);
    continue;
  }
  try {
    const bytes = await readFile(target);
    const actual = createHash('sha256').update(bytes).digest('hex');
    if (actual !== entry.sha256) failures.push(`${entry.path}: SHA-256 mismatch (expected ${entry.sha256}, got ${actual})`);
    else if (bytes.byteLength !== entry.bytes) failures.push(`${entry.path}: byte length mismatch (expected ${entry.bytes}, got ${bytes.byteLength})`);
    else process.stdout.write(`OK  ${entry.path}  sha256:${actual}\n`);
  } catch (error) {
    failures.push(`${entry.path}: ${error.message}`);
  }
}

if (failures.length) {
  process.stderr.write(failures.map(message => `FAIL ${message}`).join('\n') + '\n');
  process.exitCode = 1;
} else {
  process.stdout.write(`Verified ${manifest.files.length} files against ${manifest.algorithm}.\n`);
}
