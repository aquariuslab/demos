"""graph.py GRAPH.json [--write FILE.md] [--only ID,ID] [--refuses]: what a graph has done is worked out here and written nowhere.

a node says what it does, what it needs, which theorems it stands on, what it erases at the boundary, what is measured of
it, and its gate. it has no place to say that it is done, and a graph that gives it one is refused. this tool takes every
gate in the order the needs give. a node passes when its gate passes and everything it needs has passed.

gates
    seal      a law file gives its seal: a closed world, with nothing in it that glean did not print
    printed   a file is, byte for byte, what glean prints from a law today
    theorem   a lean file checks, and every name asked for reports its axioms, all of them allowed
    run       a program of the repository comes back with 0 and says a line that matches
    wasm      a module takes nothing in, gives out only what is listed, keeps its memory fixed and stays within its bytes
    only      the files a pattern finds are exactly the files listed
    absent    a pattern finds no file, or the words are in none of the files
    pinned    a file has the digest written beside it

a gate may be a list of gates, and then all of them have to pass. --refuses turns the answer round: it comes back with 0
when the graph is refused."""
import glob, hashlib, json, os, re, subprocess as sp, sys
from pathlib import Path

NODE = {'id', 'of', 'does', 'needs', 'by', 'erases', 'measures', 'gate'}
GRAPH = {'schema', 'name', 'says', 'theorems', 'nodes'}
AXIOMS = {'propext', 'Classical.choice', 'Quot.sound'}
PROGRAMS = {'make', 'node', 'python3'}

class Refused(Exception):
    pass

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def call(argv, **more):
    try:
        return sp.run([str(x) for x in argv], capture_output=True, text=True, timeout=3600, **more)
    except (OSError, sp.TimeoutExpired) as e:
        return sp.CompletedProcess(argv, 1, '', str(e))

def leb(b, i):
    n = s = 0
    while True:
        n |= (b[i] & 127) << s; s += 7; i += 1
        if b[i - 1] < 128:
            return n, i

def wasm(path):
    """what a module takes in, gives out and keeps, read from its own bytes"""
    b = Path(path).read_bytes()
    if b[:8] != b'\0asm\1\0\0\0':
        raise ValueError('not a module')
    i, takes, gives, memory = 8, 0, [], None
    while i < len(b):
        kind = b[i]; size, i = leb(b, i + 1); end = i + size
        if kind == 2:
            takes, _ = leb(b, i)
        elif kind == 5:
            n, j = leb(b, i)
            if n:
                flag = b[j]; low, j = leb(b, j + 1)
                memory = (low, leb(b, j)[0] if flag & 1 else None)
        elif kind == 7:
            n, j = leb(b, i)
            for _ in range(n):
                k, j = leb(b, j); gives.append(b[j:j + k].decode()); j += k + 1; _, j = leb(b, j)
        i = end
    return len(b), takes, gives, memory

class Gates:
    def __init__(self, root, glean):
        self.root, self.glean, self.seals = root, glean, {}

    def take(self, g):
        if isinstance(g, list):
            got = [self.take(x) for x in g]
            return all(ok for ok, _ in got), '; '.join(said for _, said in got)
        if not isinstance(g, dict) or not g:
            raise Refused('a gate is one of seal, printed, theorem, run, wasm, only, absent, pinned')
        kind = next(iter(g))
        if kind not in ('seal', 'printed', 'theorem', 'run', 'wasm', 'only', 'absent', 'pinned'):
            raise Refused(f'{kind} is not a gate')
        try:
            return getattr(self, kind)(g)
        except (OSError, ValueError, KeyError, IndexError, json.JSONDecodeError) as e:
            return False, f'{kind}: {e}'

    def seal(self, g):
        law = self.root / g['seal']
        if not law.exists():
            return False, f"{g['seal']} is not written"
        if law not in self.seals:
            p = call([self.glean, '--seal', law], cwd=self.root)
            self.seals[law] = json.loads(p.stdout) if p.returncode == 0 else {'refused': (p.stdout + p.stderr).strip().splitlines()[-1:]}
        s = self.seals[law]
        if 'refused' in s:
            return False, f"{g['seal']} is refused: {' '.join(s['refused'])[:140]}"
        names = [x['name'] for x in s['laws']]
        rungs = sum(x.get('rungs', 0) for x in s['laws'])
        missing = [x for x in g.get('laws', []) if x not in names] + [x for x in g.get('fns', []) if x not in s['fns']]
        ok = s['closed'] and s['foreign'] == [] and not missing and rungs >= g.get('rungs', 0)
        said = f"{s['world']}: {'closed' if s['closed'] else 'open'}, {len(s['registers'])} registers, {len(names)} laws, {rungs} crossings, {len(s['foreign'])} from outside, source {sha(law)[:12]}"
        return ok, said + (f", without {', '.join(missing)}" if missing else '')

    def printed(self, g):
        p = call([self.glean, '--law', self.root / g['from']], cwd=self.root)
        there = self.root / g['printed']
        if p.returncode or not there.exists():
            return False, f"{g['printed']} is not printed from {g['from']}"
        ok = there.read_text() == p.stdout
        return ok, f"{g['printed']} {'is' if ok else 'is not'} what {g['from']} prints, {sha(there)[:12]}"

    def theorem(self, g):
        p = call([self.glean, self.root / g['theorem']], cwd=self.root)
        log = p.stdout + p.stderr
        seen = {}
        for name, axioms in re.findall(r"^'([^']+)' depends on axioms: \[([^]]*)\]", log, re.M):
            seen[name] = {x.strip() for x in axioms.split(',') if x.strip()}
        for name in re.findall(r"^'([^']+)' does not depend on any axioms", log, re.M):
            seen[name] = set()
        bad = [n for n in g['names'] if n not in seen or seen[n] - AXIOMS]
        ok = p.returncode == 0 and not bad
        return ok, f"{len(g['names']) - len(bad)} of {len(g['names'])} theorems of {g['theorem']} stand on allowed axioms" + (f", without {', '.join(bad)}" if bad else '')

    def run(self, g):
        argv = g['run']
        inside = (self.root / argv[0]).resolve()
        if argv[0] not in PROGRAMS and not (inside.is_file() and self.root in inside.parents):
            raise Refused(f'{argv[0]} is not a program of this repository')
        if any(x in ('-c', '-e', '--eval', '-p', '--print') for x in argv[1:]):
            raise Refused('a gate runs a program that is written down, and nothing typed in its place')
        p = call([inside if argv[0] not in PROGRAMS else argv[0], *argv[1:]], cwd=self.root)
        line = next((x for x in (p.stdout + p.stderr).splitlines() if re.search(g['says'], x)), None)
        return p.returncode == 0 and line is not None, (line or f"{' '.join(argv)} did not say {g['says']}").strip()[:160]

    def wasm(self, g):
        found = sorted(glob.glob(str(self.root / g['wasm'])))
        if len(found) != 1:
            return False, f"{g['wasm']} finds {len(found)} modules"
        size, takes, gives, memory = wasm(found[0])
        extra = [x for x in gives if x not in g['gives']] if 'gives' in g else []
        fixed = memory is not None and memory[0] == memory[1]
        ok = takes == 0 and not extra and fixed and size <= g['bytes']
        return ok, f"{size:,} bytes of {g['bytes']:,}, takes {takes} in, gives {len(gives)} out" + (f" and {', '.join(extra)} unlisted" if extra else '') + (f", memory fixed at {memory[0]} pages" if fixed else ', memory not fixed')

    def only(self, g):
        found = sorted(os.path.relpath(x, self.root) for x in glob.glob(str(self.root / g['only']), recursive=True) if os.path.isfile(x))
        ok = found == sorted(g['files'])
        other = sorted(set(found) ^ set(g['files']))
        return ok, f"{g['only']} finds {len(found)} files" + ('' if ok else f", differing in {', '.join(other)[:120]}")

    def absent(self, g):
        if 'in' in g:
            files = [x for pattern in g['in'] for x in glob.glob(str(self.root / pattern), recursive=True) if os.path.isfile(x)]
            hit = [os.path.relpath(x, self.root) for x in files if re.search(g['absent'], Path(x).read_text(errors='replace'))]
            return bool(files) and not hit, f"{g['absent']} is in {len(hit)} of {len(files)} files" + (f": {', '.join(hit)[:100]}" if hit else '')
        hit = [os.path.relpath(x, self.root) for pattern in g['absent'] for x in glob.glob(str(self.root / pattern), recursive=True)]
        return not hit, f"{len(hit)} files that have to be gone" + (f": {', '.join(hit)[:120]}" if hit else '')

    def pinned(self, g):
        bad = [name for name, digest in g['pinned'].items() if not (self.root / name).is_file() or sha(self.root / name) != digest]
        return not bad, f"{len(g['pinned']) - len(bad)} of {len(g['pinned'])} files are the ones pinned" + (f", not {', '.join(bad)[:100]}" if bad else '')

def read(path):
    g = json.loads(Path(path).read_text())
    if set(g) - GRAPH:
        raise Refused(f"a graph has no place for {', '.join(sorted(set(g) - GRAPH))}")
    if g.get('schema') != 'glean.graph.v1':
        raise Refused('the schema is glean.graph.v1')
    ids = [n.get('id') for n in g['nodes']]
    if len(set(ids)) != len(ids):
        raise Refused(f"two nodes are called {next(x for x in ids if ids.count(x) > 1)}")
    for n in g['nodes']:
        if set(n) - NODE:
            raise Refused(f"{n['id']} has no place for {', '.join(sorted(set(n) - NODE))}. what is done is worked out, and never written")
        if NODE - {'needs', 'measures'} - set(n):
            raise Refused(f"{n['id']} does not say its {', '.join(sorted(NODE - {'needs', 'measures'} - set(n)))}")
        for x in n.get('needs', []):
            if x not in ids:
                raise Refused(f"{n['id']} needs {x}, and there is no {x}")
        for x in n['by']:
            if x not in g['theorems']:
                raise Refused(f"{n['id']} stands on {x}, and the graph does not say what {x} is")
    return g

def order(nodes):
    by, out, seen = {n['id']: n for n in nodes}, [], {}
    def visit(n, path):
        if seen.get(n['id']) == 1:
            raise Refused(f"{' needs '.join(path + [n['id']])}: it goes round")
        if n['id'] in seen:
            return
        seen[n['id']] = 1
        for x in n.get('needs', []):
            visit(by[x], path + [n['id']])
        seen[n['id']] = 2; out.append(n)
    for n in nodes:
        visit(n, [])
    return out

def main(argv):
    flags = [x for x in argv if x.startswith('--')]
    path = Path(next(x for x in argv if not x.startswith('--') and x.endswith('.json'))).resolve()
    write = argv[argv.index('--write') + 1] if '--write' in argv else None
    only = set(argv[argv.index('--only') + 1].split(',')) if '--only' in argv else None    # and all they need
    try:
        g = read(path)
        nodes = order(g['nodes'])
    except Refused as e:
        print(f'refused: {e}')
        return 0 if '--refuses' in flags else 2
    if '--refuses' in flags:
        print('this graph is not refused')
        return 1
    while only:
        more = {x for n in nodes if n['id'] in only for x in n.get('needs', [])} - only
        if not more:
            break
        only |= more
    root = path.parent
    gates = Gates(root, os.environ.get('GLEAN', 'glean'))
    stands, rows = {}, []
    for n in nodes:
        if only and n['id'] not in only:
            continue
        try:
            ok, said = gates.take(n['gate'])
        except Refused as e:
            print(f'refused: {n["id"]}: {e}')
            return 2
        lacking = [x for x in n.get('needs', []) if not stands.get(x)]
        stands[n['id']] = ok and not lacking
        state = 'pass' if stands[n['id']] else 'open'
        rows.append((n, state, said + (f" (needs {', '.join(lacking)})" if lacking else '')))
        print(f"{n['id']:<12}{state:<6}{said[:150]}" + (f" (needs {', '.join(lacking)})" if lacking else ''), flush=True)
    passed = sum(state == 'pass' for _, state, _ in rows)
    digest = hashlib.sha256(json.dumps([(n['id'], s, e) for n, s, e in rows]).encode()).hexdigest()
    print(f'{passed} of {len(rows)} pass, graph {sha(path)[:12]}, answers {digest[:12]}')
    if write:
        cell = lambda s: str(s).replace('|', '\\|').replace('\n', ' ')
        out = [f"# {g['name']}", '', g.get('says', ''), '',
               f"{passed} of {len(rows)} pass. printed by `tools/graph.py` from `{path.name}` ({sha(path)[:12]}), answers {digest[:12]}. no line of it is written by hand.", '',
               '## what it stands on', '', '| name | what it says |', '|---|---|']
        out += [f'| {cell(k)} | {cell(v)} |' for k, v in g['theorems'].items()]
        for part in dict.fromkeys(n['of'] for n, _, _ in rows):
            mine = [r for r in rows if r[0]['of'] == part]
            out += ['', f"## {part}", '', f"{sum(s == 'pass' for _, s, _ in mine)} of {len(mine)} pass.", '',
                    '| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |', '|---|---|---|---|---|---|---|---|']
            out += [f"| {n['id']} | {cell(n['does'])} | {cell(', '.join(n.get('needs', [])))} | {cell(', '.join(n['by']))} | {cell(n['erases'])} | {cell(n.get('measures', ''))} | {cell(e)} | {s} |" for n, s, e in mine]
        Path(write).write_text('\n'.join(out) + '\n')
    return 0 if passed == len(rows) else 1

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
