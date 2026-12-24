import glean.speak
open glean

/-! the ash of one cigarette: it breaks from the rod, falls, strikes, slides and lies still, and finds its way back to the coal -/

world ash where
  registers
    x[b,g,c]    : i32 is "a->body[$b].x[$g][$c]"
    v[b,g,c]    : i32 is "a->body[$b].v[$g][$c]"
    heat[b,g,c] : i64 is "a->body[$b].heat[$g][$c]"
    met[b,g]    : u16 is "a->body[$b].met[$g]" struck at (t - fell[b]) * 4 + e + 1 from 0
    fell[b]     : i32 is "a->fell[$b]" struck at t from -1
    top[]       : i32 is "a->top"
    falls[]     : i32 is "a->falls"
    broke[k]    : i64 is "a->fall[$k].date"
    ended[k]    : i32 is "a->fall[$k].top"
    cut[k]      : i32 is "cut[$k]"
  tables
    broken()    is "M.broken"
    bodies()    is "(s->pieces + SMOKE_LUMPS)"
    leaves(b)   is "M.leaves[$b]" all "M.leaves"
    stood(b,g,c) is "M.stood[$b][$g][$c]"
    thrown(b,g,c) is "M.thrown[$b][$g][$c]"
    woken()     is "M.n"
    awake(k)    is "M.awake[$k]"
    air(b)      is "M.air[$b]"
    push(b,g,c) is "M.push[$b][$g][$c]" all "M.push"
    on(b,g)     is "M.on[$b][$g]" all "M.on"
  looks
    breaks(t)     is "breaks(p, a, $t)" of top, falls makes broken
    broke_at(t)   is "broke_at(a, $t)" of top, falls, broke makes broken
    parts(t, cut) is "parts(a, s, p, $t, $cut)" of top, falls, fell makes leaves, stood, thrown
    wakes(t)      is "wakes(a, s, $t)" of fell makes woken, awake
    pushes(now)   is "pushes(a, s, p, t, $now)" of x, fell, met makes push, on

/-- what stands above a place leaves the rod with the pace it has. that it broke, and where, is seen before it and is seen after it -/
law breaks_off of ash "SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t" {
  borrow cut[1] {
    with breaks(t) { cut[0] += broken() }
    when cut[0] {
      with parts(t, cut[0]) {
        each j < bodies() {
          let b = body_of(s, j)
          once fell[b] when leaves(b) { each g < 3 { each c < 3 { x[b,g,c] += stood(b,g,c)  v[b,g,c] += thrown(b,g,c) } } }
        }
      }
      ended[falls[]] += top[]  broke[falls[]] += t  top[] += cut[0] - ended[falls[]]  falls[] += 1
    }
    with broke_at(t) { cut[0] -= broken() }
  }
}
/-- a push from where all of it is, friction, and the step. friction is a gear: what it takes from a pace stands in the heat -/
law moves of ash "SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t" {
  with wakes(t) {
    each e < 4 {
      with pushes(t * 4 + e + 1) {
        each k < woken() {
          let b = awake(k)
          each g < 3 {
            each c < 3 { v[b,g,c] += push(b,g,c) }
            once met[b,g] when on(b,g) & 1 {          -- ash strikes dead: a fifth of its pace comes back, half of its slide goes on
              trade v[b,g,0] by 2, heat[b,g,0] by 1
              trade v[b,g,1] by 2, heat[b,g,1] by 1
              trade v[b,g,2] by 2, heat[b,g,2] by 1
              trade v[b,g,2] by 2, heat[b,g,2] by 1
              turn v[b,g,2]
            }
            let slow = on(b,g) ? 4 : air(b)
            when e == 3 { each c < 3 { trade v[b,g,c] by slow, heat[b,g,c] by slow - 1 } }
          }
        }
      }
      each k < woken() { let b = awake(k) each g < 3 { each c < 3 { x[b,g,c] += v[b,g,c] } } }
    }
  }
}
law ash_date of ash "SmokeAsh *a, const SmokeSkin *s, const SmokePlan *p, int64_t t" { do breaks_off do moves }
def main : IO Unit := speak "" ash [ash_date.c]
