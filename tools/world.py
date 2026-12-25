"""world.py NAME what...: an instrument's world read against what the graph designates.

the graph says ahead of the build which laws a world has, what each is given and which entry of the boundary does it. this
reads the seal glean gives of law/NAME.lean, and the law's own text for what does what, and says one line.

    world.py NAME world                        a nested cursor within 4,096 bytes, closed, with nothing from outside
    world.py NAME registers                    the registers the boundary reads, each as it is declared
    world.py NAME laws A B C ...               its laws are these and no others, each an entry or done by one
    world.py NAME law A x y by ENTRY [rung]    A is given x and y and is done by ENTRY, on its rungs if it says rung
    world.py NAME law A x y by boundary [rung] A is one of the seven the boundary calls
    world.py NAME fn A                         A is a fn: worked out from numbers, kept nowhere
"""
import hashlib, json, os, re, subprocess as sp, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENTRIES = {'lays': ['across', 'down', 'f'], 'crosses': ['n'], 'touches': ['kind', 'x', 'y'], 'sees': ['x', 'y'],
           'lights': ['x', 'y', 'under'], 'rests': ['x', 'y', 'span', 'since'], 'tells': []}
READS = {'child': ('uint64_t', '2'), 't': ('int64_t', '1'), 'wide': ('int64_t', '1'), 'tall': ('int64_t', '1'),
         'fine': ('int64_t', '1'), 'rec': ('int64_t', '2'), 'lit': ('uint64_t', '1')}

def no(name, why):
    print(f'{name}: {why}')
    sys.exit(1)

def seal(name):
    law = ROOT / 'law' / f'{name}.lean'
    if not law.exists():
        no(name, f'law/{name}.lean is not written')
    stack = ''.join(hashlib.sha256((ROOT / 'stack/glean' / f).read_bytes()).hexdigest() for f in ('step.lean', 'protocol.lean', 'speak.lean'))
    key = hashlib.sha256(law.read_bytes() + stack.encode()).hexdigest()[:16]
    kept = ROOT / '.build' / f'{name}.{key}.seal.json'
    if not kept.exists():
        p = sp.run([str(ROOT / 'tools/glean'), '--seal', str(law)], capture_output=True, text=True, cwd=ROOT)
        if p.returncode:
            no(name, 'refused: ' + ' '.join((p.stdout + p.stderr).split())[:200])
        kept.parent.mkdir(exist_ok=True)
        kept.write_text(p.stdout)
    return json.loads(kept.read_text()), law.read_text()

def given(l, name):
    """what a law is given, as the names it was written with"""
    return [x.split()[-1] for x in l['given'].split(',')[1:]] if l['given'].startswith(f'{name} *w') else None

def bodies(text):
    """every law and part with the text of its step"""
    text = re.sub(r'/-.*?-/', ' ', text, flags=re.S)
    text = re.sub(r'--[^\n]*', ' ', text)
    marks = [(m.start(), m.group(2)) for m in re.finditer(r'^\s*(law|part)\s+(\w+)', text, re.M)]
    end = re.search(r'^\s*def\s+main\b', text, re.M)
    marks.append((end.start() if end else len(text), None))
    return {name: text[at:marks[i + 1][0]] for i, (at, name) in enumerate(marks[:-1])}

def does(body):
    return set(re.findall(r'\b(?:do|undo)\s+(\w+)', body))

def reach(steps, entry):
    seen, go = set(), [entry]
    while go:
        a = go.pop()
        if a in seen or a not in steps:
            continue
        seen.add(a); go += does(steps[a])
    return seen

def on_rungs(body, law):
    """whether law is done inside a rungs block of this step"""
    for m in re.finditer(r'\brungs\s+\w+\s+of\s+[^{]*\{', body):
        depth, i = 1, m.end()
        while i < len(body) and depth:
            depth += {'{': 1, '}': -1}.get(body[i], 0); i += 1
        if re.search(rf'\b(?:do|undo)\s+{law}\b', body[m.end():i]):
            return True
    return False

def main(argv):
    name, what, rest = argv[0], argv[1], argv[2:]
    s, text = seal(name)
    laws = {l['name']: l for l in s['laws']}
    steps = bodies(text)
    if what == 'world':
        if not (s.get('nested') and s.get('closed')):
            no(name, 'the world is not nested: write  world ' + name + ' nested where')
        if s['world'] != name:
            no(name, f"the world is called {s['world']}")
        if s['foreign'] or s['lent'] or any(l['asks'] or l['borrows'] for l in s['laws']):
            no(name, 'something in it comes from outside or is borrowed')
        if not 0 < s['cursor_bytes'] <= 4096 or any(r['laid'] not in (['1'], ['2']) for r in s['registers']):
            no(name, f"the cursor is {s['cursor_bytes']} bytes")
        print(f"{name}: a nested cursor of {s['cursor_bytes']} bytes, closed, {len(s['registers'])} registers of one or two places, nothing from outside")
    elif what == 'registers':
        have = {r['name']: (r['type'], r['laid'][0]) for r in s['registers']}
        wrong = [k for k, v in READS.items() if have.get(k) != v]
        if wrong:
            no(name, 'the boundary cannot read ' + ', '.join(wrong))
        print(f'{name}: the boundary reads child, t, wide, tall, fine, rec and lit, each as it is declared')
    elif what == 'laws':
        want, have = set(rest), set(laws)
        if want != have:
            no(name, 'its laws are not the ones designated: ' + ', '.join(sorted(want ^ have)))
        reached = set().union(*(reach(steps, e) for e in ENTRIES))
        idle = sorted(have - reached)
        if idle:
            no(name, 'done by no entry: ' + ', '.join(idle))
        print(f'{name}: {len(have)} laws, each one designated, each an entry or done by one')
    elif what == 'law':
        law, rung = rest[0], rest[-1] == 'rung'
        args = rest[1:rest.index('by')]
        by = rest[rest.index('by') + 1]
        if law not in laws:
            no(name, f'{law} is not a law of the world')
        if given(laws[law], name) != args:
            no(name, f"{law} is given {', '.join(given(laws[law], name) or ['something unnamed'])}")
        said = f"{name}: {law}({', '.join(args)}) is a law of the world, "
        if by == 'boundary':
            if ENTRIES.get(law) != args:
                no(name, f'{law} is not an entry of the boundary')
            if rung and laws[law]['rungs'] < 1:
                no(name, f'{law} has no rungs')
            print(said + 'an entry of the boundary' + (' on its rungs' if rung else ''))
        else:
            if by not in ENTRIES or law not in reach(steps, by) or law == by:
                no(name, f'{law} is not done by {by}')
            if rung and not any(on_rungs(steps[a], law) for a in reach(steps, by) if a in steps):
                no(name, f'{law} is not done on the rungs of {by}')
            print(said + f'done by {by}' + (' on its rungs' if rung else ''))
    elif what == 'fn':
        if rest[0] not in s['fns']:
            no(name, f'{rest[0]} is not a fn of the world')
        print(f'{name}: {rest[0]} is a fn of the world: worked out, kept nowhere')
    else:
        no(name, f'{what} is not something a world is asked')

if __name__ == '__main__':
    main(sys.argv[1:])
