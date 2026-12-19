from pathlib import Path
import subprocess,re,struct,sys
s=subprocess.check_output(['llvm-objdump','-d','linked.wasm'],text=True)
match=re.search(r'i32.const\s+(\d+)\s*\n[^\n]*i32.const\s+0\s*\n[^\n]*i32.const\s+1\s*\n[^\n]*i32.atomic.rmw.cmpxchg',s)
guard=int(match[1])
assert 28*65536<=guard<768*65536 and guard%4==0
name=b'fluid.owner'
owner=bytes([len(name)])+name+struct.pack('<III',28*65536,guard,768*65536)
program=Path('linked.wasm').read_bytes()+bytes([0,len(owner)])+owner
Path(sys.argv[1]).write_bytes(program)
print('fluid.owner',guard,'bytes',len(program))
