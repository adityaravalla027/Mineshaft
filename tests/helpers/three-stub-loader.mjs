import path from 'node:path';
import { pathToFileURL } from 'node:url';

const stubUrl = pathToFileURL(path.resolve('tests/helpers/three-stub.mjs')).href;

export async function resolve(specifier, context, nextResolve) {
  if (specifier === 'three') return { url: stubUrl, shortCircuit: true };
  return nextResolve(specifier, context);
}