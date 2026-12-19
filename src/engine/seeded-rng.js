/** Small deterministic xorshift32 stream for reproducible simulation decisions. */
export function createSeededRandom(seed) {
  if (!Number.isSafeInteger(seed) || seed < 0 || seed > 0xffffffff) {
    throw new RangeError('seed must be an unsigned 32-bit integer');
  }
  // xorshift32 has an all-zero absorbing state; remap it to a non-zero seed.
  let state = seed >>> 0;
  if (state === 0) state = 0x6d2b79f5;

  const random = () => {
    state ^= state << 13;
    state ^= state >>> 17;
    state ^= state << 5;
    state >>>= 0;
    return state / 0x100000000;
  };

  random.nextUint32 = () => {
    random();
    return state;
  };
  random.getState = () => state;
  return random;
}