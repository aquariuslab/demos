"""Cross-check the qrun ABI, source declaration, compiler seal and C layout."""
import json
import re
import sys
from pathlib import Path

seal = Path(sys.argv[1] if len(sys.argv)>1 else 'generated/seal.json')
inc = seal.with_name('circuit.inc' + ('.new' if seal.suffix=='.new' else ''))
s = json.loads(seal.read_text())
c = inc.read_text()
source = Path('circuit.lean').read_text()
def require(ok, why):
    if not ok:
        raise SystemExit('qbit nested layout rejected: ' + why)

require(re.search(r'^world cursor nested where$', source, re.M), 'use a nested cursor')
require(s.get('nested') is True and s.get('closed') is True and s['world']=='cursor', 'open or flat world')
require(all(s.get(k)==[] for k in ('foreign','lent','fns')), 'external state')
names = 'root clock power exchange control rotate mix tradeSites'.split()
dims = [(k,'uint64_t',['2' if k=='rotate' else '1']) for k in names]
require([(r['name'],r['type'],r['laid']) for r in s['registers']]==dims, 'cursor registers')
require(s['cursor_bytes']==72, 'cursor byte count')
require([r['name'] for r in s['laws']]==['plan','moveRoot'], 'laws')
fields = ''.join(f'{t}{k}[{d[0]}];' for k,t,d in dims)
flat = ''.join(c.split())
require('typedefstructcursor{'+fields+'}cursor;' in flat, 'generated fields differ from the seal')
require('_Static_assert(sizeof(cursor)<=4096,' in flat, 'missing compiler bound')
print('nested cursor verified | 9 words | 72 bytes | closed')
