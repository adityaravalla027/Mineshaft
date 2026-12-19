export function hash2(x, z, seed) {
  let n = Math.imul(x, 374761393) + Math.imul(z, 668265263) + Math.imul(seed, 1442695041);
  n = Math.imul(n ^ (n >>> 13), 1274126177);
  return ((n ^ (n >>> 16)) >>> 0) / 4294967295;
}
export function hash3(x, y, z, seed) {
  return hash2(x + Math.imul(y, 1597334677), z - Math.imul(y, 3812015801), seed);
}
const fade = t => t * t * (3 - 2 * t);
export function valueNoise2(x, z, seed) {
  const ix = Math.floor(x), iz = Math.floor(z), fx = fade(x - ix), fz = fade(z - iz);
  const a = hash2(ix, iz, seed), b = hash2(ix + 1, iz, seed), c = hash2(ix, iz + 1, seed), d = hash2(ix + 1, iz + 1, seed);
  return (a + (b-a)*fx) + ((c + (d-c)*fx) - (a + (b-a)*fx)) * fz;
}
export function fbm2(x, z, seed, octaves = 4) {
  let sum = 0, amp = .5, norm = 0, frequency = 1;
  for (let i=0;i<octaves;i++) { sum += valueNoise2(x*frequency, z*frequency, seed+i*1013)*amp; norm += amp; amp *= .5; frequency *= 2.03; }
  return sum / norm;
}