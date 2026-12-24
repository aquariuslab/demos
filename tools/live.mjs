// live.mjs NAME: is what the host serves the module built here? the host is the one cut/NAME.toml routes to
import { readFileSync, readdirSync } from 'node:fs';

const name = process.argv[2];
const no = (why) => { console.log(`${name}: ${why}`); process.exit(1); };
const here = (path) => new URL(`../${path}`, import.meta.url);
let toml = '';
try { toml = readFileSync(here(`cut/${name}.toml`), 'utf8'); } catch { no(`cut/${name}.toml is not written`); }
const host = /pattern\s*=\s*"([^"/*]+)/.exec(toml)?.[1];
if (!host) no('no host is routed');
let built = [];
try { built = readdirSync(here(`site/${name}/`)).filter((f) => /\.[0-9a-f]{12}\.wasm$/.test(f)); } catch { /* nothing is built */ }
if (built.length !== 1) no(`${built.length} modules are built here`);
const mine = /\.([0-9a-f]{12})\.wasm$/.exec(built[0])[1];
const page = await (await fetch(`https://${host}/`)).text();
const served = /\.([0-9a-f]{12})\.wasm/.exec(page)?.[1];
if (served !== mine) no(`live serves ${served}, and ${mine} is built here`);
console.log(`${name}: live serves ${served}, the module built here`);
