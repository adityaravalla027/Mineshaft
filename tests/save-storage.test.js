import test from 'node:test';
import assert from 'node:assert/strict';
import { saveWorld, loadWorld } from '../src/persistence/save.js';

function installFakeIndexedDB({ failTransaction = false } = {}) {
  const rows = new Map();
  const state = { opened: 0, closed: 0 };
  globalThis.indexedDB = {
    open() {
      const request = {};
      queueMicrotask(() => {
        const db = {
          objectStoreNames: { contains: name => name === 'worlds' },
          close() { state.closed += 1; },
          transaction() {
            const tx = {
              objectStore() {
                return {
                  put(value) {
                    const req = { result: value.id };
                    queueMicrotask(() => {
                      if (failTransaction) {
                        tx.error = new Error('simulated write failure');
                        tx.onerror?.();
                      } else {
                        rows.set(value.id, value);
                        tx.oncomplete?.();
                      }
                    });
                    return req;
                  },
                  get(key) {
                    const req = { result: rows.get(key) ?? null };
                    queueMicrotask(() => tx.oncomplete?.());
                    return req;
                  },
                };
              },
            };
            return tx;
          },
        };
        state.opened += 1;
        request.result = db;
        request.onsuccess?.();
      });
      return request;
    },
  };
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { storage: { persist: async () => true } } });
  globalThis.localStorage = {
    value: null,
    setItem(_key, value) { this.value = value; },
    getItem() { return this.value; },
  };
  return { rows, state };
}

test('successful IndexedDB save closes its connection and loads the stored world', async () => {
  const { rows, state } = installFakeIndexedDB();
  assert.equal(await saveWorld({ version: 3, seed: 42 }), true);
  assert.equal(state.opened, 1);
  assert.equal(state.closed, 1);
  assert.equal(rows.get('main').seed, 42);
  const loaded = await loadWorld();
  assert.equal(loaded.seed, 42);
  assert.equal(state.closed, 2);
});

test('failed IndexedDB transaction closes its connection and falls back to localStorage', async () => {
  const { state } = installFakeIndexedDB({ failTransaction: true });
  assert.equal(await saveWorld({ version: 3, seed: 99 }), true);
  assert.equal(state.opened, 1);
  assert.equal(state.closed, 1);
  assert.equal(JSON.parse(localStorage.value).seed, 99);
});

test('load ignores malformed fallback data', async () => {
  installFakeIndexedDB({ failTransaction: true });
  localStorage.value = '{not-json';
  assert.equal(await loadWorld(), null);
});