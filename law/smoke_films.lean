import glean.speak
open glean

/-! the smoke of one cigarette: two films of parcels, and the wind each makes for the other -/

world films where
  registers
    xa[i] : 0..<131072 is "s->x[0][$i]"
    ya[i] : 0..<131072 is "s->y[0][$i]"
    za[i] : 0..<262144 is "s->z[0][$i]"
    ua[i] : -3936..<3937 is "s->cx[0][$i]"
    va[i] : -3936..<3937 is "s->cy[0][$i]"
    wa[i] : -3936..<3937 is "s->cz[0][$i]"
    xb[i] : 0..<131072 is "s->x[1][$i]"
    yb[i] : 0..<131072 is "s->y[1][$i]"
    zb[i] : 0..<262144 is "s->z[1][$i]"
    ub[i] : -3936..<3937 is "s->cx[1][$i]"
    vb[i] : -3936..<3937 is "s->cy[1][$i]"
    wb[i] : -3936..<3937 is "s->cz[1][$i]"
    d[k]  : i32 is "d[$k]"
  tables
    coming()  is "s->coming"
    comer(j)  is "s->comer[$j]"
    born(j,q) is "s->birth[$j].at[$q]"
    spun(j,q) is "s->birth[$j].spin[$q]"
    walked()  is "s->walked"
    walk(q)   is "s->walk[$q]"
    dx(i)     is "s->dx[$i]" all "s->dx"
    dy(i)     is "s->dy[$i]" all "s->dy"
    dz(i)     is "s->dz[$i]" all "s->dz"
    kx(i)     is "s->kx[$i]" all "s->kx"
    ky(i)     is "s->ky[$i]" all "s->ky"
    place(k)  is "s->turn.place[$k]"
    sign(k)   is "s->turn.sign[$k]"
    lean(k)   is "s->turn.lean[$k]"
    rise(k)   is "s->turn.rise[$k]" all "s->turn"
  looks
    births(t) is "births(w, s, $t)" makes coming, comer, born, spun
    wind_a(t) is "wind_of(s, 0, $t)" of xa, ya, za, ua, va, wa makes dx, dy, dz, kx, ky
    wind_b(t) is "wind_of(s, 1, $t)" of xb, yb, zb, ub, vb, wb makes dx, dy, dz, kx, ky
    turned(t) is "turned(s, $t)" makes place, sign, lean, rise

/-- who comes at a date leaves the magazine for the edge of the paper, or for the breath -/
law comes of films "const SmokeWorld *w, Scratch *s, int64_t t" {
  with births(t) {
    each j < coming() {
      let i = comer(j)
      xa[i] += born(j,0)  ya[i] += born(j,1)  za[i] += born(j,2)  ua[i] += spun(j,0)  va[i] += spun(j,1)  wa[i] += spun(j,2)
      xb[i] += born(j,0)  yb[i] += born(j,1)  zb[i] += born(j,2)  ub[i] += spun(j,0)  vb[i] += spun(j,1)  wb[i] += spun(j,2)
    }
  }
}
/-- the smoke of film a drags the air, and the air moves film b. warm smoke turns it -/
law drifts of films "Scratch *s, int64_t t" {
  with wind_a(t) {
    each q < walked() {
      let i = walk(q)
      xb[i] += dx(i)  yb[i] += dy(i)  zb[i] += dz(i)  ub[i] += kx(i)  vb[i] += ky(i)
    }
  }
}
/-- the difference between the films is turned about the origin by a lifted rotation, and their middle stands -/
law turns of films "Scratch *s, int64_t t" {
  with turned(t) {
    each q < walked() {
      let i = walk(q)
      borrow d[3] {
        d[0] += apart(xa[i], xb[i], 131072)  xa[i] -= xb[i] + d[0]  xb[i] += halve(d[0])
        d[1] += apart(ya[i], yb[i], 131072)  ya[i] -= yb[i] + d[1]  yb[i] += halve(d[1])
        d[2] += apart(za[i], zb[i], 262144)  za[i] -= zb[i] + d[2]  zb[i] += halve(d[2])
        d[0] <-> d[place(0)]  d[1] <-> d[place(1)]
        each k < 3 { when sign(k) { turn d[k] } }
        d[0] -= s_round(d[1] * lean(0), 10)  d[1] += s_round(d[0] * rise(0), 10)  d[0] -= s_round(d[1] * lean(0), 10)
        d[1] -= s_round(d[2] * lean(1), 10)  d[2] += s_round(d[1] * rise(1), 10)  d[1] -= s_round(d[2] * lean(1), 10)
        xb[i] -= halve(d[0])  xa[i] += xb[i] + d[0]  d[0] -= apart(xa[i], xb[i], 131072)
        yb[i] -= halve(d[1])  ya[i] += yb[i] + d[1]  d[1] -= apart(ya[i], yb[i], 131072)
        zb[i] -= halve(d[2])  za[i] += zb[i] + d[2]  d[2] -= apart(za[i], zb[i], 262144)
      }
    }
  }
}
/-- one date. it reads one film and moves the other, and the next one reads the other -/
law films_date of films "const SmokeWorld *w, Scratch *s, int64_t t" {
  do comes
  when !(t & 1) { do drifts }
  when t & 1 {
    do drifts where wind_a = wind_b, xa = xb, ya = yb, za = zb, ua = ub, va = vb, wa = wb, xb = xa, yb = ya, zb = za, ub = ua, vb = va, wb = wa
    do turns
  }
}
def main : IO Unit := speak "" films [films_date.c]
