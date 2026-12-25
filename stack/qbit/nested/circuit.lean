import glean.speak
open glean

/- A site selects a split in qbit coordinates. The two children stay in
   the inner store. Only the current root and clocks pass through here.
   Rotation counts are read modulo eight. A reverse step negates them. -/
world cursor nested where
  registers
    root[k < 1] : u64
    clock[k < 1] : u64
    power[k < 1] : u64
    exchange[k < 1] : u64
    control[k < 1] : u64
    rotate[k < 2] : u64
    mix[k < 1] : u64
    tradeSites[k < 1] : u64

/- The C kernel applies these operations at the two branches of a split.
   For the adjoint it visits the operations in the opposite order. -/
law plan(g) of cursor {
  when g == 8 || g == 9 { control[0] ^= 1 }
  when g == 10 { tradeSites[0] ^= 1 }
  when g == 0 || g == 1 || g == 8 { exchange[0] ^= 1 }
  when g == 1 { rotate[0] += 6  rotate[1] += 2 }
  when g == 2 || g == 9 { rotate[1] += 4 }
  when g == 3 { rotate[1] += 2 }
  when g == 4 { rotate[1] -= 2 }
  when g == 5 { mix[0] += 1 }
  when g == 6 { rotate[1] += 1 }
  when g == 7 { rotate[1] -= 1 }
}

/- The inverse circuit reconstructs the other endpoint of each XOR.
   The law does not retain a list of old roots. -/
law moveRoot(delta, g) of cursor {
  root[0] ^= delta
  clock[0] += 1
  when g == 5 { power[0] += 1 }
}

def main : IO Unit := speak "" cursor [plan.c, moveRoot.c]
