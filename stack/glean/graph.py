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
GATE_KINDS = ('seal', 'printed', 'theorem', 'run', 'wasm', 'only', 'absent', 'pinned')
SEAL_KEYS = {'glean', 'world', 'closed', 'registers', 'fns', 'laws', 'foreign'}

class Refused(Exception):
    pass

def validate_gate(g):
    if isinstance(g, list):
        if not g:
            raise Refused('a gate list cannot be empty')
        for item in g:
            validate_gate(item)
        return
    if not isinstance(g, dict) or not g:
        raise Refused('a gate is one of seal, printed, theorem, run, wasm, only, absent, pinned')
    kind = next(iter(g))
    if kind not in GATE_KINDS:
        raise Refused(f'{kind} is not a gate')
    if kind == 'theorem':
        names = g.get('names')
        if not isinstance(g.get('theorem'), str) or not g['theorem'].strip():
            raise Refused('theorem gate requires a theorem file')
        if not isinstance(names, list) or not names or not all(isinstance(x, str) and x.strip() for x in names):
            raise Refused('theorem gate requires a non-empty list of theorem names')
    elif kind == 'pinned':
        pinned = g.get('pinned')
        if not isinstance(pinned, dict) or not pinned:
            raise Refused('pinned gate requires a non-empty mapping of files to digests')
        for k, v in pinned.items():
            if not isinstance(k, str) or not k.strip() or not isinstance(v, str) or not re.fullmatch(r'[0-9a-f]{64}', v):
                raise Refused(f'pinned gate requires a 64-hex sha256 digest for {k}')
    elif kind == 'absent':
        if 'in' in g:
            if not isinstance(g['in'], list) or not g['in'] or not isinstance(g.get('absent'), str) or not g['absent']:
                raise Refused('absent-in gate requires non-empty pattern and file list')
        elif not isinstance(g.get('absent'), list) or not g['absent']:
            raise Refused('absent gate requires a non-empty list of patterns')
    elif kind == 'only':
        if not isinstance(g.get('files'), list) or not g['files']:
            raise Refused('only gate requires a non-empty list of expected files')
    elif kind == 'run':
        if not isinstance(g.get('run'), list) or not g['run'] or not all(isinstance(x, str) and x for x in g['run']):
            raise Refused('run gate requires a non-empty command')
        if not isinstance(g.get('says'), str) or not g['says']:
            raise Refused('run gate requires a non-empty says pattern')
    elif kind == 'seal':
        if not isinstance(g.get('seal'), str) or not g['seal'].strip():
            raise Refused('seal gate requires a law file')
    elif kind == 'printed':
        if not isinstance(g.get('printed'), str) or not g['printed'].strip() or not isinstance(g.get('from'), str) or not g['from'].strip():
            raise Refused('printed gate requires printed and from paths')
    elif kind == 'wasm':
        if not isinstance(g.get('wasm'), str) or not g['wasm'].strip() or not isinstance(g.get('bytes'), int) or g['bytes'] <= 0:
            raise Refused('wasm gate requires a wasm path and positive byte limit')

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
        validate_gate(g)
        if isinstance(g, list):
            got = [self.take(x) for x in g]
            return all(ok for ok, _ in got), '; '.join(said for _, said in got)
        kind = next(iter(g))
        try:
            return getattr(self, kind)(g)
        except (OSError, ValueError, KeyError, IndexError, TypeError, json.JSONDecodeError) as e:
            return False, f'{kind}: {e}'

    def seal(self, g):
        law = self.root / g['seal']
        if not law.exists():
            return False, f"{g['seal']} is not written"
        if law not in self.seals:
            p = call([self.glean, '--seal', law], cwd=self.root)
            if p.returncode != 0 or not p.stdout.strip():
                self.seals[law] = {'refused': (p.stdout + p.stderr).strip().splitlines()[-1:] or [f'exit {p.returncode}']}
            else:
                try:
                    parsed = json.loads(p.stdout)
                except json.JSONDecodeError as e:
                    self.seals[law] = {'refused': [f'invalid seal json: {e}']}
                else:
                    if not isinstance(parsed, dict) or (SEAL_KEYS - set(parsed)):
                        missing_keys = sorted(SEAL_KEYS - set(parsed)) if isinstance(parsed, dict) else ['object']
                        self.seals[law] = {'refused': [f"incomplete seal report, missing {', '.join(missing_keys)}"]}
                    elif (not isinstance(parsed['world'], str) or not parsed['world']
                          or not isinstance(parsed['closed'], bool)
                          or not isinstance(parsed['registers'], list)
                          or not isinstance(parsed['fns'], list)
                          or not isinstance(parsed['laws'], list)
                          or not isinstance(parsed['foreign'], list)
                          or not parsed['laws']):
                        self.seals[law] = {'refused': ['incomplete or malformed seal fields']}
                    else:
                        self.seals[law] = parsed
        s = self.seals[law]
        if 'refused' in s:
            return False, f"{g['seal']} is refused: {' '.join(s['refused'])[:140]}"
        if any(not isinstance(x, dict) or not isinstance(x.get('name'), str) or not x['name'] for x in s['laws']):
            return False, f"{g['seal']} has malformed law entries in seal report"
        names = [x['name'] for x in s['laws']]
        rungs = sum(x.get('rungs', 0) for x in s['laws'])
        missing = [x for x in g.get('laws', []) if x not in names] + [x for x in g.get('fns', []) if x not in s['fns']]
        nested_ok = True
        if g.get('nested') or s.get('nested'):
            cb = s.get('cursor_bytes')
            nested_ok = (s.get('nested') is True and isinstance(cb, int) and 0 < cb <= 4096)
        ok = s['closed'] is True and s['foreign'] == [] and bool(names) and not missing and rungs >= g.get('rungs', 0) and nested_ok
        said = f"{s['world']}: {'closed' if s['closed'] else 'open'}, {len(s['registers'])} registers, {len(names)} laws, {rungs} crossings, {len(s['foreign'])} from outside, source {sha(law)[:12]}"
        if not nested_ok:
            said += ', invalid nested cursor report'
        return ok, said + (f", without {', '.join(missing)}" if missing else '')

    def printed(self, g):
        p = call([self.glean, '--law', self.root / g['from']], cwd=self.root)
        there = self.root / g['printed']
        if p.returncode or not p.stdout or not there.exists():
            return False, f"{g['printed']} is not printed from {g['from']}"
        ok = there.read_text() == p.stdout
        return ok, f"{g['printed']} {'is' if ok else 'is not'} what {g['from']} prints, {sha(there)[:12]}"

    def theorem(self, g):
        p = call([self.glean, self.root / g['theorem']], cwd=self.root)
        log = p.stdout + p.stderr
        seen = {}
        conflicts = set()
        for line in log.splitlines():
            m_dep = re.match(r"^'([^']+)' depends on axioms: \[([^]]*)\]\s*$", line)
            if m_dep:
                name = m_dep.group(1)
                ax = {x.strip() for x in m_dep.group(2).split(',') if x.strip()}
                if name in seen and seen[name] != ax:
                    conflicts.add(name)
                seen[name] = ax
                continue
            m_none = re.match(r"^'([^']+)' does not depend on any axioms\s*$", line)
            if m_none:
                name = m_none.group(1)
                ax = set()
                if name in seen and seen[name] != ax:
                    conflicts.add(name)
                seen[name] = ax
                continue
            m_mal = re.match(r"^'([^']+)' depends on axioms:", line)
            if m_mal:
                conflicts.add(m_mal.group(1))
        if conflicts:
            return False, f"conflicting or malformed axiom reports for {', '.join(sorted(conflicts))} in {g['theorem']}"
        bad = [n for n in g['names'] if n not in seen or seen[n] - AXIOMS]
        ok = p.returncode == 0 and bool(g['names']) and not bad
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
    try:
        g = json.loads(Path(path).read_text())
    except (OSError, json.JSONDecodeError) as e:
        raise Refused(f'cannot read graph: {e}')
    if not isinstance(g, dict):
        raise Refused('graph root must be a json object')
    if set(g) - GRAPH:
        raise Refused(f"a graph has no place for {', '.join(sorted(set(g) - GRAPH))}")
    if g.get('schema') != 'glean.graph.v1':
        raise Refused('the schema is glean.graph.v1')
    if not isinstance(g.get('theorems'), dict) or not g['theorems']:
        raise Refused('a graph requires a non-empty theorems map')
    if not isinstance(g.get('nodes'), list) or not g['nodes']:
        raise Refused('a graph requires at least one node')
    ids = []
    for n in g['nodes']:
        if not isinstance(n, dict):
            raise Refused('every node must be a json object')
        nid = n.get('id')
        if not isinstance(nid, str) or not nid.strip():
            raise Refused('every node requires a non-empty string id')
        ids.append(nid)
    if len(set(ids)) != len(ids):
        raise Refused(f"two nodes are called {next(x for x in ids if ids.count(x) > 1)}")
    for n in g['nodes']:
        if set(n) - NODE:
            raise Refused(f"{n['id']} has no place for {', '.join(sorted(set(n) - NODE))}. what is done is worked out, and never written")
        if NODE - {'needs', 'measures'} - set(n):
            raise Refused(f"{n['id']} does not say its {', '.join(sorted(NODE - {'needs', 'measures'} - set(n)))}")
        if not isinstance(n['by'], list) or not n['by']:
            raise Refused(f"{n['id']} must stand on at least one theorem")
        for x in n.get('needs', []):
            if x not in ids:
                raise Refused(f"{n['id']} needs {x}, and there is no {x}")
        for x in n['by']:
            if x not in g['theorems']:
                raise Refused(f"{n['id']} stands on {x}, and the graph does not say what {x} is")
        validate_gate(n['gate'])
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
    json_args = [x for x in argv if not x.startswith('--') and x.endswith('.json')]
    if not json_args:
        print('refused: no graph json path given')
        return 2
    path = Path(json_args[0]).resolve()
    write = None
    if '--write' in argv:
        wi = argv.index('--write')
        if wi + 1 >= len(argv) or argv[wi + 1].startswith('--'):
            print('refused: --write requires a destination path')
            return 2
        write = argv[wi + 1]
    only = None
    if '--only' in argv:
        oi = argv.index('--only')
        if oi + 1 >= len(argv) or argv[oi + 1].startswith('--'):
            print('refused: --only requires a comma-separated list of node ids')
            return 2
        raw_only = argv[oi + 1].split(',')
        if any(not x.strip() for x in raw_only):
            print('refused: --only contains an empty node id')
            return 2
        only = {x.strip() for x in raw_only}
    try:
        g = read(path)
        nodes = order(g['nodes'])
        if only is not None:
            known = {n['id'] for n in nodes}
            unknown = sorted(only - known)
            if unknown:
                raise Refused(f"unknown graph node(s) in --only: {', '.join(unknown)}")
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
    if not rows:
        print('refused: zero graph nodes checked')
        return 2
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
