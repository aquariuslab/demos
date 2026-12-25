import Lean
import glean.protocol

/-!
# how a step is written, and how it is said in c

`world` names the registers a law is about, the tables it finds and the looks it may ask. `law` writes a law, once and forward. a
law that would lose anything is refused where it stands, in words. what is not refused is a theorem, and it is printed as c for the
way out and for the way back.
-/

namespace glean

/-! ### the world -/

structure Table where
  name : String
  index : List String
  place : String
  all : String                                         -- the whole of it, for the count of what a look saw
deriving Repr, Inhabited
structure Look where
  name : String
  index : List String
  call : String
  reads : List String
  makes : List String
deriving Repr, Inhabited
/-- what is worked out from numbers alone: it holds nothing, so it loses nothing, and it is written here like everything else -/
structure Fn where
  name : String
  args : List String
  body : Ex
deriving Repr, Inhabited
structure Place where
  name : String
  regs : Layout                                          -- with the sizes, where glean lays the memory out
  tables : List Table
  looks : List Look
  fns : List Fn
  closed : Bool                                        -- all of it is written here: no table, no look, no place and no call that glean did not print
  nested : Bool := false                                 -- closed cursor with a fixed boundary
deriving Repr, Inhabited
def Place.decl (p : Place) : Decl := p.regs.map (·.1)
/-- a wire: it is nothing before it is borrowed and nothing after, so it is laid where it is borrowed and nowhere else -/
def Place.lent (p : Place) : List String := (p.regs.filter fun (r, n) => n = [] && r.place == r.name ++ String.join (r.index.map (s!"[${·}]"))).map (·.1.name)
def Place.look (p : Place) (f : String) : Look := (p.looks.find? (·.name == f)).getD ⟨f, [], f ++ "?", [], []⟩
def St.with (p : Place) (f : String) (args : List Ex) (s : St) : St := .given f args (p.look f).reads (p.look f).makes s

def machine : String → Option (Ring × String)
  | "i8" => some (⟨-2 ^ 7, 2 ^ 8⟩, "int8_t") | "i16" => some (⟨-2 ^ 15, 2 ^ 16⟩, "int16_t") | "i32" => some (⟨-2 ^ 31, 2 ^ 32⟩, "int32_t") | "i64" => some (⟨-2 ^ 63, 2 ^ 64⟩, "int64_t")
  | "u8" => some (⟨0, 2 ^ 8⟩, "uint8_t") | "u16" => some (⟨0, 2 ^ 16⟩, "uint16_t") | "u32" => some (⟨0, 2 ^ 32⟩, "uint32_t") | "u64" => some (⟨0, 2 ^ 64⟩, "uint64_t") | _ => none

/-! ### in c -/

def ops : List String := ["*", "/", "%", "+", "-", "<<", ">>", "<", "<=", ">", ">=", "==", "!=", "&", "^", "|", "&&", "||"]
/-- for numbers with thirty-two bits after the point: their product, their quotient, a root, a logarithm, the long side of a corner and the root of a product, exact and printed here.
for numbers the way a machine holds them, a single as its thirty-two bits with the sign carried up and a double as its sixty-four: a sum, a difference, a product, a quotient,
what is left, which of two is more, a product and a sum made at once, a root, and each kind made from another. each is the one answer the standard names.
for a whole number of sixty-four bits: a sum, a difference and a product carried around at the ends, and its bits moved up or down with nothing brought in -/
def exact : List (String × Nat) := [("mulq", 2), ("divq", 2), ("sqrtq", 1), ("log2q", 1), ("hypq", 2), ("rootq", 2),
  ("addf", 2), ("subf", 2), ("mulf", 2), ("divf", 2), ("remf", 2), ("cmpf", 2), ("fmaf", 3), ("addd", 2), ("subd", 2), ("muld", 2), ("divd", 2), ("remd", 2), ("cmpd", 2), ("fmad", 3),
  ("sqrtd", 1), ("ftod", 1), ("dtof", 1), ("itof", 1), ("ltof", 1), ("itod", 1), ("ltod", 1), ("ftoi", 1), ("ftol", 1), ("dtoi", 1), ("dtol", 1),
  ("addl", 2), ("subl", 2), ("mull", 2), ("shll", 2), ("shrl", 2)]
/-- `$b` in a place is the b it is asked for -/
def fill (f : String) (names vals : List String) : String :=
  ((names.zip vals).mergeSort (fun a b => a.1.length ≥ b.1.length)).foldl (fun s (n, v) => s.replace s!"${n}" v) f
abbrev Said := List (String × String)
def saying (p : Place) (f : String) (i : List String) : String :=
  match f, i with
  | "-", [a] | "!", [a] | "~", [a] => s!"({f}{a})" | "?", [c, a, b] => s!"({c} ? {a} : {b})"
  | _, _ => match ops.contains f, i with
    | true, [a, b] => s!"({a} {f} {b})"
    | false, _ => if exact.contains (f, i.length) && !p.fns.any (·.name == f) then s!"glean_{f}({", ".intercalate i})" else
      match p.tables.find? (·.name == f) with | some t => fill t.place t.index i | none => s!"{f}({", ".intercalate i})"
    | _, _ => match p.tables.find? (·.name == f) with | some t => fill t.place t.index i | none => s!"{f}({", ".intercalate i})"
mutual
def Ex.c (p : Place) (n : Said) : Ex → String
  | .num k => if k < 0 then s!"({k})" else if k < 2147483648 then toString k else s!"INT64_C({k})"
  | .var x => (n.lookup x).getD x | .at a i => let r := p.decl.reg a; fill r.place r.index (cs p n i) | .seen f i => saying p f (cs p n i)
def cs (p : Place) (n : Said) : List Ex → List String
  | [] => [] | e :: l => e.c p n :: cs p n l
end

def bits (r : Reg) : Bool := r.ring.m == (2 ^ r.ring.m.toNat.log2 : Nat)
def whole (r : Reg) : Bool := match ["i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64"].filterMap machine |>.find? (·.2 == r.type) with | some (t, _) => t == r.ring | none => false
/-- a change of a register as the machine makes it: the numbers go round where the register does -/
def Reg.change (r : Reg) (o : Act) (at_ e : String) : String :=
  let u := if r.type == "int64_t" || r.type == "uint64_t" then "uint64_t" else "uint32_t"
  let v := match o with | .add => s!"({u}){at_} + ({u})({e})" | .sub => s!"({u}){at_} - ({u})({e})" | .flip => s!"({u}){at_} ^ ({u})({e})" | .turn => s!"0u - ({u}){at_}"
  if whole r then s!"{at_} = ({r.type})({v});"
  else if bits r && r.ring.lo == 0 then s!"{at_} = ({r.type})(({v}) & {r.ring.m - 1}u);"
  else match o with
    | .turn => s!"{at_} = ({r.type})glean_round(0, -{at_}, {r.ring.lo}, {r.ring.m});"
    | _ => s!"glean_true((int64_t)({e}) == (int32_t)({e})); {at_} = ({r.type})glean_round({at_}, {if o == .sub then "-" else ""}({e}), {r.ring.lo}, {r.ring.m});"

/-- without the brackets that stand round all of it -/
def bare (s : String) : String :=
  let l := s.toList
  let rec go (d : Nat) : List Char → Bool
    | [] => false | [')'] => d == 1 | '(' :: r => go (d + 1) r | ')' :: r => d > 1 && go (d - 1) r | _ :: r => d > 0 && go d r
  if l.head? == some '(' && go 0 l then String.ofList (l.drop 1).dropLast else s

def Look.c (l : Look) (args : List String) : String := fill l.call l.index (args.map bare) ++ ";"
def St.c (p : Place) (names : Said) (d : String) (k : Nat) : St → String
  | .skip => ""
  | .act o a i e => let r := p.decl.reg a; s!"{d}{r.change o (fill r.place r.index (cs p names i)) (e.c p names)}\n"
  | .swap a i b j => let r := p.decl.reg a; let q := p.decl.reg b; s!"{d}GLEAN_SWAP({r.type}, {fill r.place r.index (cs p names i)}, {fill q.place q.index (cs p names j)});\n"
  | .trade a i m b j o => let r := p.decl.reg a; let q := p.decl.reg b
      s!"{d}GLEAN_TRADE({r.type}, {fill r.place r.index (cs p names i)}, {m.c p names}, {q.type}, {fill q.place q.index (cs p names j)}, {o.c p names});\n"
  | .seq s t => s.c p names d k ++ t.c p names d k
  | .when c s => s!"{d}if ({bare (c.c p names)}) \{\n{s.c p names (d ++ "    ") k}{d}}\n"
  | .let x e s => s!"{d}\{\n{d}    const __auto_type {x} = {e.c p names};\n{s.c p names (d ++ "    ") k}{d}}\n"
  | .each true x e s => s!"{d}for (int32_t {x} = 0, end{k} = (int32_t)({e.c p names}); {x} < end{k}; {x}++) \{\n{s.c p names (d ++ "    ") (k + 1)}{d}}\n"
  | .each false x e s => s!"{d}for (int32_t {x} = (int32_t)({e.c p names}); {x}-- > 0;) \{\n{s.c p names (d ++ "    ") (k + 1)}{d}}\n"
  | .once out a i c s =>
      let r := p.decl.reg a; let at_ := fill r.place r.index (cs p names i); let z := p.decl.before a
      let now := match r.clock with | some (_, e) => e.c p (r.index.zip (cs p names i) ++ names) | none => "0"
      if out then s!"{d}\{\n{d}    const int64_t now{k} = {now};\n{d}    glean_true(now{k} != {z} && ({r.type})now{k} == now{k} && {at_} != now{k});\n{d}    if ({at_} == {z} && {c.c p names}) \{\n{d}        {at_} = ({r.type})now{k};\n{s.c p names (d ++ "        ") (k + 1)}{d}    }\n{d}}\n"
      else s!"{d}if ({at_} == ({r.type})({now})) \{\n{s.c p names (d ++ "    ") (k + 1)}{d}    {at_} = {z};\n{d}    glean_true({c.c p names});\n{d}} else glean_true(!({at_} == {z} && {c.c p names}));\n"
  | .given f l _ ts s =>
      let call := (p.look f).c (cs p names l)
      let sum := " + ".intercalate (ts.filterMap fun t => (p.tables.find? (·.name == t)).bind fun t => if t.all == "" then none else some s!"glean_sum(&{t.all}, sizeof({t.all}))")
      let body := s.c p names (d ++ "    ") (k + 1)
      if sum == "" then s!"{d}\{\n{d}    {call}\n{body}{d}}\n"
      else s!"{d}\{\n{d}    {call}\n#ifdef GLEAN_TRUE\n{d}    const uint64_t saw{k} = {sum};\n#endif\n{body}#ifdef GLEAN_TRUE\n{d}    {call}\n{d}    glean_true(saw{k} == {sum});\n#endif\n{d}}\n"
  | .lend a n s => let r := p.decl.reg a
      -- a strung borrowing gives back what it was lent as nothing by its form (`strung_nothing`), and its run is asked nothing
      let asks := if s.strung p.decl a then "" else String.join ((List.range n).map fun j => s!"{d}    glean_true({a}[{j}] == 0);\n")
      s!"{d}\{\n{d}    {r.type} {a}[{n}] = \{ 0 };\n{s.c p names (d ++ "    ") k}{asks}{d}}\n"
/-- a step, out and back -/
def St.print (s : St) (p : Place) (name args : String) : String :=
  s!"static void {name}({args}) \{\n{s.c p [] "    " 0}}\nstatic void {name}_back({args}) \{\n{s.back.c p [] "    " 0}}\n"

def Fn.c (p : Place) (f : Fn) : String :=
  s!"static inline __attribute__((unused)) int64_t {f.name}({if f.args.isEmpty then "void" else ", ".intercalate (f.args.map (s!"int64_t {·}"))}) \{ return {bare (f.body.c p [])}; }\n"
/-- the bytes of a world, as c counts them -/
def Place.bytes (p : Place) : String := " + ".intercalate ((p.regs.filter (·.2 ≠ [])).map fun (r, n) => " * ".intercalate (s!"sizeof({r.type})" :: n.map (s!"({·})")))
/-- the memory of a world that glean lays out itself: every byte of it belongs to a register -/
def Place.print (p : Place) : String :=
  let own := p.regs.filter (·.2 ≠ [])
  String.join (p.fns.map (Fn.c p)) ++ if own.isEmpty then "" else
    s!"typedef struct {p.name} \{\n" ++ String.join (own.map fun (r, n) => s!"    {r.type} {r.name}{String.join (n.map fun k => s!"[{k}]")};\n") ++ s!"} {p.name};\n_Static_assert(sizeof({p.name}) == {" + ".intercalate (own.map fun (r, n) => " * ".intercalate (s!"sizeof({r.type})" :: n.map (s!"({·})")))}, \"every byte is a register's\");\n"

def head : String := "#ifndef GLEAN_SAID
#define GLEAN_SAID
#include <stddef.h>
#include <stdint.h>
/* with GLEAN_TRUE every number the theorem asks for is looked at, and at the end it says how many were not so */
#ifdef GLEAN_TRUE
#include <stdio.h>
static int64_t glean_asked, glean_wrong;
#define glean_true(c) ((void)(glean_asked++, glean_wrong += !(c)))
static __attribute__((destructor)) void glean_says(void) { fprintf(stderr, \"%lld numbers were asked for and %lld of them were wrong\\n\", (long long)glean_asked, (long long)glean_wrong); }
static inline __attribute__((unused)) uint64_t glean_sum(const void *p, size_t n) {
    const unsigned char *b = (const unsigned char *)p; uint64_t h = 1469598103934665603u;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211u;
    return h;
}
#else
#define glean_true(c) ((void)0)
#endif
/* v + e in the m numbers from lo on, for a v that is one of them */
static inline __attribute__((unused)) int32_t glean_round(int32_t v, int32_t e, int32_t lo, int32_t m) {
    v += e % m; v -= m & -(v >= lo + m); v += m & -(v < lo);
    return v;
}
static inline __attribute__((unused)) int64_t glean_rest(int64_t a, int64_t m) { const int64_t r = a % m; return r < 0 ? r + m : r; }
/* numbers with thirty-two bits after the point. the product and the quotient are worked out on twice the width, so nothing is rounded but the last bit */
static inline __attribute__((unused)) int64_t glean_mulq(int64_t a, int64_t b) { return (int64_t)(((__int128)a * b) >> 32); }
static inline __attribute__((unused)) uint64_t glean_div128(uint64_t hi, uint64_t lo, uint64_t d) {
#if defined(__x86_64__)
    uint64_t q, r; __asm__(\"divq %4\" : \"=a\"(q), \"=d\"(r) : \"a\"(lo), \"d\"(hi), \"r\"(d) : \"cc\"); (void)r; return q;
#else
    return (uint64_t)((((unsigned __int128)hi << 64) | lo) / d);
#endif
}
static inline __attribute__((unused)) int64_t glean_divq(int64_t a, int64_t b) {
    const uint64_t ua = a < 0 ? 0 - (uint64_t)a : (uint64_t)a, ub = b < 0 ? 0 - (uint64_t)b : (uint64_t)b, most = UINT64_MAX >> 1;
    if (b == 0) return 0;
    uint64_t q = (ua >> 32) >= ub ? most : glean_div128(ua >> 32, ua << 32, ub);
    if (q > most) q = most;
    return (a < 0) != (b < 0) ? -(int64_t)q : (int64_t)q;
}
/* the largest number whose square is not more than n, for n under 2^126. the machine is asked for a first guess and no more:
   the guess is brought home on whole numbers, so the answer is the same on every machine */
static inline __attribute__((unused)) uint64_t glean_root128(unsigned __int128 n) {
    const uint64_t hi = (uint64_t)(n >> 64);
    int s = hi ? 64 - __builtin_clzll(hi) : 0;
    if (n == 0) return 0;
    s += s & 1;
    uint64_t r = (uint64_t)__builtin_sqrt((double)(uint64_t)(n >> s)) << (s / 2);
    if (r == 0) r = 1;
    if (s && hi < r) r = (r + glean_div128(hi, (uint64_t)n, r)) / 2;
    while ((unsigned __int128)r * r > n) r--;
    while ((unsigned __int128)(r + 1) * (r + 1) <= n) r++;
    return r;
}
static inline __attribute__((unused)) int64_t glean_sqrtq(int64_t a) { return a <= 0 ? 0 : (int64_t)glean_root128((unsigned __int128)(uint64_t)a << 32); }
/* the long side of a corner, and the root of a product: both squares are kept whole on twice the width, so small numbers lose nothing */
static inline __attribute__((unused)) int64_t glean_hypq(int64_t a, int64_t b) {
    const uint64_t x = a < 0 ? 0 - (uint64_t)a : (uint64_t)a, y = b < 0 ? 0 - (uint64_t)b : (uint64_t)b;
    if ((x | y) >> 62) return (int64_t)glean_root128((unsigned __int128)(x >> 1) * (x >> 1) + (unsigned __int128)(y >> 1) * (y >> 1)) * 2;
    return (int64_t)glean_root128((unsigned __int128)x * x + (unsigned __int128)y * y);
}
static inline __attribute__((unused)) int64_t glean_rootq(int64_t a, int64_t b) {
    if (a == 0 || b == 0 || (a < 0) != (b < 0)) return 0;
    return (int64_t)glean_root128((unsigned __int128)(a < 0 ? 0 - (uint64_t)a : (uint64_t)a) * (b < 0 ? 0 - (uint64_t)b : (uint64_t)b));
}
static inline __attribute__((unused)) int64_t glean_log2q(int64_t a) {
    if (a <= 0) return -(INT64_C(64) << 32);
    const int e = 63 - __builtin_clzll((uint64_t)a);
    int64_t r = (int64_t)(e - 32) * (INT64_C(1) << 32);
    uint64_t m = e >= 32 ? (uint64_t)a >> (e - 32) : (uint64_t)a << (32 - e);
    for (int i = 31; i >= 12; i--) { m = (uint64_t)(((unsigned __int128)m * m) >> 32); if (m >= (UINT64_C(2) << 32)) { m >>= 1; r |= INT64_C(1) << i; } }
    return r;
}
/* numbers the way a machine holds them. a single is its thirty-two bits with the sign carried up, a double is its sixty-four, and what
   is no number has one pattern. each word is the one answer the standard names, so any two machines say the same */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#elif defined(__GNUC__)
#pragma GCC optimize(\"fp-contract=off\")
#endif
static inline __attribute__((unused)) float glean_f(int64_t a) { union { uint32_t u; float f; } c; c.u = (uint32_t)a; return c.f; }
static inline __attribute__((unused)) double glean_d(int64_t a) { union { uint64_t u; double f; } c; c.u = (uint64_t)a; return c.f; }
static inline __attribute__((unused)) int64_t glean_fb(float f) { union { uint32_t u; float f; } c; c.f = f; return f != f ? INT64_C(0x7fc00000) : (int64_t)(int32_t)c.u; }
static inline __attribute__((unused)) int64_t glean_db(double f) { union { uint64_t u; double f; } c; c.f = f; return f != f ? INT64_C(0x7ff8000000000000) : (int64_t)c.u; }
#define GLEAN_FLOAT(n, T, get, e) static inline __attribute__((unused)) int64_t glean_##n(int64_t a, int64_t b) { const T x = get(a), y = get(b); return e; }
GLEAN_FLOAT(addf, float, glean_f, glean_fb(x + y)) GLEAN_FLOAT(subf, float, glean_f, glean_fb(x - y)) GLEAN_FLOAT(mulf, float, glean_f, glean_fb(x * y)) GLEAN_FLOAT(divf, float, glean_f, glean_fb(x / y))
GLEAN_FLOAT(remf, float, glean_f, glean_fb(__builtin_fmodf(x, y))) GLEAN_FLOAT(cmpf, float, glean_f, x < y ? -1 : x > y ? 1 : x == y ? 0 : 2)
GLEAN_FLOAT(addd, double, glean_d, glean_db(x + y)) GLEAN_FLOAT(subd, double, glean_d, glean_db(x - y)) GLEAN_FLOAT(muld, double, glean_d, glean_db(x * y)) GLEAN_FLOAT(divd, double, glean_d, glean_db(x / y))
GLEAN_FLOAT(remd, double, glean_d, glean_db(__builtin_fmod(x, y))) GLEAN_FLOAT(cmpd, double, glean_d, x < y ? -1 : x > y ? 1 : x == y ? 0 : 2)
static inline __attribute__((unused)) int64_t glean_fmaf(int64_t a, int64_t b, int64_t c) { return glean_fb(__builtin_fmaf(glean_f(a), glean_f(b), glean_f(c))); }
static inline __attribute__((unused)) int64_t glean_fmad(int64_t a, int64_t b, int64_t c) { return glean_db(__builtin_fma(glean_d(a), glean_d(b), glean_d(c))); }
static inline __attribute__((unused)) int64_t glean_sqrtd(int64_t a) { return glean_db(__builtin_sqrt(glean_d(a))); }
static inline __attribute__((unused)) int64_t glean_ftod(int64_t a) { return glean_db((double)glean_f(a)); }
static inline __attribute__((unused)) int64_t glean_dtof(int64_t a) { return glean_fb((float)glean_d(a)); }
static inline __attribute__((unused)) int64_t glean_itof(int64_t a) { return glean_fb((float)(int32_t)a); }
static inline __attribute__((unused)) int64_t glean_ltof(int64_t a) { return glean_fb((float)a); }
static inline __attribute__((unused)) int64_t glean_itod(int64_t a) { return glean_db((double)(int32_t)a); }
static inline __attribute__((unused)) int64_t glean_ltod(int64_t a) { return glean_db((double)a); }
/* a whole number from one with a fraction: toward nothing, held at both ends, and nothing for what is no number */
static inline __attribute__((unused)) int64_t glean_ftoi(int64_t a) { const float x = glean_f(a); return x != x ? 0 : x >= 2147483648.0f ? INT32_MAX : x <= -2147483648.0f ? INT32_MIN : (int32_t)x; }
static inline __attribute__((unused)) int64_t glean_ftol(int64_t a) { const float x = glean_f(a); return x != x ? 0 : x >= 9223372036854775808.0f ? INT64_MAX : x <= -9223372036854775808.0f ? INT64_MIN : (int64_t)x; }
static inline __attribute__((unused)) int64_t glean_dtoi(int64_t a) { const double x = glean_d(a); return x != x ? 0 : x >= 2147483648.0 ? INT32_MAX : x <= -2147483648.0 ? INT32_MIN : (int32_t)x; }
static inline __attribute__((unused)) int64_t glean_dtol(int64_t a) { const double x = glean_d(a); return x != x ? 0 : x >= 9223372036854775808.0 ? INT64_MAX : x <= -9223372036854775808.0 ? INT64_MIN : (int64_t)x; }
/* a whole number of sixty-four bits, carried around at the ends: a sum, a difference, a product, and its bits moved up or down with nothing brought in */
static inline __attribute__((unused)) int64_t glean_addl(int64_t a, int64_t b) { return (int64_t)((uint64_t)a + (uint64_t)b); }
static inline __attribute__((unused)) int64_t glean_subl(int64_t a, int64_t b) { return (int64_t)((uint64_t)a - (uint64_t)b); }
static inline __attribute__((unused)) int64_t glean_mull(int64_t a, int64_t b) { return (int64_t)((uint64_t)a * (uint64_t)b); }
static inline __attribute__((unused)) int64_t glean_shll(int64_t a, int64_t s) { return (int64_t)((uint64_t)a << (s & 63)); }
static inline __attribute__((unused)) int64_t glean_shrl(int64_t a, int64_t s) { return (int64_t)((uint64_t)a >> (s & 63)); }
#define GLEAN_SWAP(T, a, b) do { const T s_ = (a); (a) = (b); (b) = s_; } while (0)
/* a mod m and b mod n change places */
#define GLEAN_TRADE(A, a, m, B, b, n) do { \\
    const int64_t m_ = (m), n_ = (n), a_ = (a), b_ = (b); int64_t p_, q_; \\
    glean_true(m_ > 0 && n_ > 0); \\
    const int64_t r_ = glean_rest(a_, m_), s_ = glean_rest(b_, n_); \\
    glean_true(!__builtin_mul_overflow((a_ - r_) / m_, n_, &p_) && !__builtin_add_overflow(p_, s_, &p_) && p_ == (A)p_); \\
    glean_true(!__builtin_mul_overflow((b_ - s_) / n_, m_, &q_) && !__builtin_add_overflow(q_, r_, &q_) && q_ == (B)q_); \\
    p_ = (a_ - r_) / m_ * n_ + s_; q_ = (b_ - s_) / n_ * m_ + r_; \\
    (a) = (A)p_; (b) = (B)q_; } while (0)
#endif
"

/-! ### why a step is refused -/

def meets (l m : List String) : Option String := l.find? m.contains
/-- what a part of a step does to what the look above it was handed -/
def St.stirs (D : Decl) (f : String) (R : List String) : St → Option String
  | .skip => none
  | .act _ a _ _ => one a | .swap a _ b _ | .trade a _ _ b _ _ => (one a).orElse fun _ => one b
  | .seq s t => (s.stirs D f R).orElse fun _ => t.stirs D f R | .when _ s | .lend _ _ s => s.stirs D f R
  | .let x _ s | .each _ x _ s => (s.stirs D f R).orElse fun _ => (R.find? fun b => (D.names b).contains x).map fun b => s!"{x} is named again under {f}, and the clock of {b} goes by the first {x}"
  | .once _ a _ _ s => (s.stirs D f R).orElse fun _ => clock a
  | .given _ _ _ ts s => (s.stirs D f R).orElse fun _ => (R.find? fun b => !apart (D.sees b) ts).map fun b => s!"the clock of {b} goes by a table that is made again under {f}"
where
  clock (a : String) : Option String := (R.find? fun b => (D.reads b).contains a).map fun b => s!"{f} is handed {b}, whose clock goes by {a}, and its part of the step changes {a}"
  one (a : String) : Option String := if R.contains a then some s!"{f} is handed {a}, and its part of the step changes {a}: on the way back it would see another world" else clock a
def St.loses (p : Place) : St → Option String
  | .skip => none
  | .act o a i e =>
      let r := p.decl.reg a; let line := r.change o (fill r.place r.index (cs p [] i)) (e.c p [])
      if !(o.may r.ring) then some s!"{line}  {a} is not held in whole bits, so its bits can not be flipped"
      else if (readss i).contains a || !e.clear a i then some s!"{line}  {a} is changed by what {a} itself says, and nothing could bring it back"
      else none
  | .swap a i b j =>
      if (p.decl.reg a).ring ≠ (p.decl.reg b).ring then some s!"{a} and {b} do not hold the same numbers, so they can not change places"
      else if let some x := meets [a, b] (readss i ++ readss j) then some s!"where {a} and {b} stand is found by reading {x}, and the way back could not find them" else none
  | .trade a i m b j n =>
      if a == b then some s!"{a} can not trade with itself"
      else if let some x := meets [a, b] (readss i ++ readss j ++ m.reads ++ n.reads) then some s!"{a} and {b} trade by what {x} says, and {x} is one of them" else none
  | .seq s t => (s.loses p).orElse fun _ => t.loses p | .lend _ _ s => s.loses p
  | .when c s => (s.loses p).orElse fun _ => (meets s.writes c.reads).map fun x => s!"when {c.c p []}: {x} is changed inside, so the way back could not tell whether it was so"
  | .let x e s => (s.loses p).orElse fun _ => (meets s.writes e.reads).map fun y => s!"let {x} = {e.c p []}: {y} is changed inside, so the way back would find another {x}"
  | .each _ x n s => (s.loses p).orElse fun _ => (meets s.writes n.reads).map fun y => s!"each {x} < {n.c p []}: {y} is changed inside, so the way back would not know how many"
  | .once _ a i _ s => (s.loses p).orElse fun _ =>
      if !p.decl.clocked a then some s!"{a} has no clock, so it can not be struck"
      else if s.writes.contains a then some s!"{a} is struck and then changed"
      else if (readss i ++ p.decl.reads a).contains a then some s!"the clock of {a} reads {a}"
      else (meets s.writes (readss i ++ p.decl.reads a)).map fun y => s!"{y} is changed after {a} is struck by it, so the way back would not find the moment"
  | .given f l R ts s => (s.loses p).orElse fun _ =>
      if let some y := meets s.writes (readss l) then some s!"{f} is asked with {y}, which is changed before it is asked again"
      else if let some y := s.stirs p.decl f R then some y
      else if !(R.all fun b => apart (p.decl.sees b) ts) then some s!"a clock of what {f} is handed reads a table {f} makes" else none

/-! ### a closed world -/

mutual
def Ex.calls : Ex → List String | .num _ | .var _ => [] | .at _ i => callss i | .seen f i => f :: callss i
def callss : List Ex → List String | [] => [] | e :: l => e.calls ++ callss l
end
def St.exs : St → List Ex
  | .skip => [] | .act _ _ i e => e :: i | .swap _ i _ j => i ++ j | .trade _ i m _ j n => m :: n :: i ++ j
  | .seq s t => s.exs ++ t.exs | .when c s => c :: s.exs | .let _ e s => e :: s.exs | .each _ _ n s => n :: s.exs
  | .once _ _ i c s => c :: i ++ s.exs | .given _ l _ _ s => l ++ s.exs | .lend _ _ s => s.exs
def St.asked : St → List String
  | .given f _ _ _ s => f :: s.asked | .seq s t => s.asked ++ t.asked
  | .when _ s | .let _ _ s | .each _ _ _ s | .once _ _ _ _ s | .lend _ _ s => s.asked | _ => []
def written (p : Place) (f : String) : Bool := ops.contains f || ["-", "!", "~", "?"].contains f || p.fns.any (·.name == f) || p.tables.any (·.name == f) || exact.any (·.1 == f)
/-- how many times a step crosses a date on its rungs: one rung for every one the date is written with -/
def St.rungs : St → Nat
  | .each _ j (.num 63) (.when (.seen "&" [.seen ">>" [_, .var k], .num 1]) s) => (if j == k then 1 else 0) + s.rungs
  | .seq s t => s.rungs + t.rungs
  | .when _ s | .let _ _ s | .each _ _ _ s | .once _ _ _ _ s | .given _ _ _ _ s | .lend _ _ s => s.rungs
  | _ => 0
/-- the borrowings in a step: what is borrowed, and the step that has the use of it -/
def St.lends : St → List (String × St)
  | .lend a _ s => (a, s) :: s.lends | .seq s t => s.lends ++ t.lends
  | .when _ s | .let _ _ s | .each _ _ _ s | .once _ _ _ _ s | .given _ _ _ _ s => s.lends | _ => []
/-- what a step calls that glean did not print -/
def Place.asks (p : Place) (s : St) : List String :=
  ((callss s.exs ++ callss (p.regs.filterMap fun (r, _) => r.clock.map (·.2)) ++ callss (p.fns.map (·.body))).filter (!written p ·)).eraseDups
/-- why a world is not what it says it is -/
def Place.wrong (p : Place) : Option String :=
  if p.nested && (!p.closed || !cursorFits p.regs) then
    some s!"{p.name} needs a closed cursor of 1 to 4096 bytes with one or two places per register"
  else match p.fns.find? (·.body.reads ≠ []) with
  | some f => some s!"{f.name} reads a register. a fn is worked out from numbers alone"
  | none =>
    if !p.closed then none
    else if !p.tables.isEmpty || !p.looks.isEmpty then some s!"{p.name} is closed: it has no tables and no looks. what a look found is a law, done and undone"
    else match p.regs.find? (fun (r, n) => n = [] && !p.lent.contains r.name) with
      | some (r, _) => some s!"{p.name} is closed: {r.name} is laid here, with how many of it there are, or it is lent"
      | none => (((callss (p.fns.map (·.body))).filter (!written p ·)).head?).map fun f => s!"{p.name} is closed, and {f} is not written in glean. say it under fns"
mutual
/-- a wire asked for past the places that were borrowed -/
def Ex.past (B : List (String × Nat)) : Ex → Option String
  | .num _ | .var _ => none
  | .at a i => (match B.lookup a, i with | some n, [.num k] => if k < 0 || k ≥ n then some s!"{a}[{k}] is past the {n} that were borrowed" else none | _, _ => none).orElse fun _ => pasts B i
  | .seen _ i => pasts B i
def pasts (B : List (String × Nat)) : List Ex → Option String | [] => none | e :: l => (e.past B).orElse fun _ => pasts B l
end
/-- the wires a step touches while they are not borrowed, and the wires it asks for past what was borrowed -/
def St.loose (L : List String) (B : List (String × Nat)) : St → Option String
  | .skip => none
  | .act _ a i e => (bare (a :: readss i ++ e.reads)).orElse fun _ => pasts B (.at a i :: [e])
  | .swap a i b j => (bare (a :: b :: readss i ++ readss j)).orElse fun _ => pasts B [.at a i, .at b j]
  | .trade a i m b j n => (bare (a :: b :: readss i ++ readss j ++ m.reads ++ n.reads)).orElse fun _ => pasts B [.at a i, .at b j, m, n]
  | .seq s t => (s.loose L B).orElse fun _ => t.loose L B
  | .when c s => (bare c.reads).orElse fun _ => (c.past B).orElse fun _ => s.loose L B
  | .let _ e s => (bare e.reads).orElse fun _ => (e.past B).orElse fun _ => s.loose L B
  | .each _ _ n s => (bare n.reads).orElse fun _ => (n.past B).orElse fun _ => s.loose L B
  | .once _ a i c s => (bare (a :: readss i ++ c.reads)).orElse fun _ => (pasts B (.at a i :: [c])).orElse fun _ => s.loose L B
  | .given _ l _ _ s => (bare (readss l)).orElse fun _ => (pasts B l).orElse fun _ => s.loose L B
  | .lend a n s => s.loose (L.filter (· != a)) ((a, n) :: B)
where
  bare (l : List String) : Option String := (l.find? L.contains).map fun a => s!"{a} is lent: it is nothing before and nothing after, and here it is used without being borrowed"
/-- why a law is not of a closed world -/
def Place.shut (p : Place) (s : St) (named : Bool) : Option String :=
  if !p.closed then none
  else if p.nested && !s.lends.isEmpty then some s!"{p.name} is nested. use a scalar or child pair in its cursor for temporary work"
  else if !named then some s!"{p.name} is closed: a law of it names what it is given, as  law name(a, b) of {p.name}"
  else match s.asked.head? with
    | some f => some s!"{p.name} is closed, and {f} is a look. write what it finds as a law, do it and undo it"
    | none => ((p.asks s).head?.map fun f => s!"{p.name} is closed, and {f} is not written in glean. say it under fns").orElse fun _ => s.loose p.lent []

/-! ### how it is written -/

declare_syntax_cat gex
declare_syntax_cat gst (behavior := both)
declare_syntax_cat gty
syntax num : gex
syntax ident : gex
syntax ident noWs "[" gex,* "]" : gex
syntax ident noWs "(" gex,* ")" : gex
syntax "(" gex ")" : gex
syntax:75 "-" gex:75 : gex
syntax:75 "!" gex:75 : gex
syntax:75 "~" gex:75 : gex
syntax:70 gex:70 " * " gex:71 : gex
syntax:70 gex:70 " / " gex:71 : gex
syntax:70 gex:70 " % " gex:71 : gex
syntax:65 gex:65 " + " gex:66 : gex
syntax:65 gex:65 " - " gex:66 : gex
syntax:60 gex:60 " << " gex:61 : gex
syntax:60 gex:60 " >> " gex:61 : gex
syntax:50 gex:51 " < " gex:51 : gex
syntax:50 gex:51 " <= " gex:51 : gex
syntax:50 gex:51 " > " gex:51 : gex
syntax:50 gex:51 " >= " gex:51 : gex
syntax:50 gex:51 " == " gex:51 : gex
syntax:50 gex:51 " != " gex:51 : gex
syntax:46 gex:46 " & " gex:47 : gex
syntax:44 gex:44 " ^ " gex:45 : gex
syntax:42 gex:42 " | " gex:43 : gex
syntax:35 gex:36 " && " gex:35 : gex
syntax:30 gex:31 " || " gex:30 : gex
syntax:20 gex:21 " ? " gex:20 " : " gex:20 : gex

syntax "{" gst* "}" : gst
syntax ident noWs "[" gex,* "]" " += " gex : gst
syntax ident noWs "[" gex,* "]" " -= " gex : gst
syntax ident noWs "[" gex,* "]" " ^= " gex : gst
syntax &"turn " ident noWs "[" gex,* "]" : gst
syntax ident noWs "[" gex,* "]" " <-> " ident noWs "[" gex,* "]" : gst
syntax &"trade " ident noWs "[" gex,* "]" &" by " gex ", " ident noWs "[" gex,* "]" &" by " gex : gst
syntax &"when " gex gst : gst
syntax "let " ident " = " gex : gst
syntax &"each " ident " < " gex:51 gst : gst
syntax &"once " ident noWs "[" gex,* "]" &" when " gex gst : gst
syntax "with " ident noWs "(" gex,* ")" gst : gst
syntax "do " ident (" where " (ident " = " ident),+)? : gst
syntax &"rungs " ident &" of " gex gst : gst
syntax &"undo " ident (" where " (ident " = " ident),+)? : gst
syntax &"borrow " ident noWs "[" num "]" gst : gst
syntax "ex!" gex : term
syntax "st!" ident gst : term
open Lean in
macro_rules
  | `(ex! $n:num) => `(Ex.num $n)
  | `(ex! $x:ident) => `(Ex.var $(quote (toString x.getId)))
  | `(ex! $a:ident[$i,*]) => `(Ex.at $(quote (toString a.getId)) [$[ex! $i],*])
  | `(ex! $a:ident($i,*)) => `(Ex.seen $(quote (toString a.getId)) [$[ex! $i],*])
  | `(ex! ($a)) => `(ex! $a)
  | `(ex! -$a) => `(Ex.seen "-" [ex! $a]) | `(ex! !$a) => `(Ex.seen "!" [ex! $a]) | `(ex! ~$a) => `(Ex.seen "~" [ex! $a])
  | `(ex! $a * $b) => `(Ex.seen "*" [ex! $a, ex! $b]) | `(ex! $a / $b) => `(Ex.seen "/" [ex! $a, ex! $b]) | `(ex! $a % $b) => `(Ex.seen "%" [ex! $a, ex! $b])
  | `(ex! $a + $b) => `(Ex.seen "+" [ex! $a, ex! $b]) | `(ex! $a - $b) => `(Ex.seen "-" [ex! $a, ex! $b])
  | `(ex! $a << $b) => `(Ex.seen "<<" [ex! $a, ex! $b]) | `(ex! $a >> $b) => `(Ex.seen ">>" [ex! $a, ex! $b])
  | `(ex! $a < $b) => `(Ex.seen "<" [ex! $a, ex! $b]) | `(ex! $a <= $b) => `(Ex.seen "<=" [ex! $a, ex! $b])
  | `(ex! $a > $b) => `(Ex.seen ">" [ex! $a, ex! $b]) | `(ex! $a >= $b) => `(Ex.seen ">=" [ex! $a, ex! $b])
  | `(ex! $a == $b) => `(Ex.seen "==" [ex! $a, ex! $b]) | `(ex! $a != $b) => `(Ex.seen "!=" [ex! $a, ex! $b])
  | `(ex! $a & $b) => `(Ex.seen "&" [ex! $a, ex! $b]) | `(ex! $a ^ $b) => `(Ex.seen "^" [ex! $a, ex! $b]) | `(ex! $a | $b) => `(Ex.seen "|" [ex! $a, ex! $b])
  | `(ex! $a && $b) => `(Ex.seen "&&" [ex! $a, ex! $b]) | `(ex! $a || $b) => `(Ex.seen "||" [ex! $a, ex! $b])
  | `(ex! $c ? $a : $b) => `(Ex.seen "?" [ex! $c, ex! $a, ex! $b])
open Lean in
macro_rules
  | `(st! $p { $s* }) => do
      let mut o ← `(St.skip)
      for q in s.reverse do
        match q with
        | `(gst| let $x = $e) => o ← `(St.let $(quote (toString x.getId)) (ex! $e) $o)
        | _ => o ← `(St.seq (st! $p $q) $o)
      pure o
  | `(st! $_p $a:ident[$i,*] += $e) => `(St.act .add $(quote (toString a.getId)) [$[ex! $i],*] (ex! $e))
  | `(st! $_p $a:ident[$i,*] -= $e) => `(St.act .sub $(quote (toString a.getId)) [$[ex! $i],*] (ex! $e))
  | `(st! $_p $a:ident[$i,*] ^= $e) => `(St.act .flip $(quote (toString a.getId)) [$[ex! $i],*] (ex! $e))
  | `(st! $_p turn $a:ident[$i,*]) => `(St.act .turn $(quote (toString a.getId)) [$[ex! $i],*] (.num 0))
  | `(st! $_p $a:ident[$i,*] <-> $b:ident[$j,*]) => `(St.swap $(quote (toString a.getId)) [$[ex! $i],*] $(quote (toString b.getId)) [$[ex! $j],*])
  | `(st! $_p trade $a:ident[$i,*] by $m, $b:ident[$j,*] by $n) => `(St.trade $(quote (toString a.getId)) [$[ex! $i],*] (ex! $m) $(quote (toString b.getId)) [$[ex! $j],*] (ex! $n))
  | `(st! $p when $c $s) => `(St.when (ex! $c) (st! $p $s))
  | `(st! $p each $x < $n $s) => `(St.each true $(quote (toString x.getId)) (ex! $n) (st! $p $s))
  | `(st! $p once $a:ident[$i,*] when $c $s) => `(St.once true $(quote (toString a.getId)) [$[ex! $i],*] (ex! $c) (st! $p $s))
  | `(st! $p with $f($i,*) $s) => `(St.with $p $(quote (toString f.getId)) [$[ex! $i],*] (st! $p $s))
  | `(st! $p rungs $j:ident of $n $s) => `(St.each true $(quote (toString j.getId)) (Ex.num 63) (St.when (Ex.seen "&" [Ex.seen ">>" [(ex! $n), Ex.var $(quote (toString j.getId))], Ex.num 1]) (st! $p $s)))
  | `(st! $_p do $q) => `($q)
  | `(st! $_p do $q where $[$a = $b],*) => do
      let l : Array (TSyntax `term) ← (a.zip b).mapM fun (x, y) => `(($(quote (toString x.getId)), $(quote (toString y.getId))))
      `(St.named (fun x => (List.lookup x [$l,*]).getD x) $q)
  | `(st! $p undo $q $[where $[$a = $b],*]?) => match a, b with
    | some a, some b => `(St.back (st! $p do $q where $[$a = $b],*))
    | _, _ => `(St.back $q)
  | `(st! $p borrow $a[$n] $s) => `(St.lend $(quote (toString a.getId)) $n (st! $p $s))

syntax gsize := ident (" < " gex:51)?
syntax gclock := &" struck" &" at " gex &" from " "-"? num
syntax greg := atomic(ident noWs "[") gsize,* "]" " : " gty (&" is " str)? (&" lent")? (gclock)?
syntax gtable := atomic(ident noWs "(") ident,* ")" &" is " str (&" all " str)?
syntax glook := atomic(ident noWs "(") ident,* ")" &" is " str (&" of " ident,+)? &" makes " ident,+
syntax gfn := atomic(ident noWs "(") ident,* ")" " = " gex
syntax ident : gty
syntax "-"? num "..<" num (&" as " ident)? : gty
syntax (docComment)? "world " ident (&" closed")? (&" nested")? " where" &" registers" (ppLine colGt greg)* (&" fns" (ppLine colGt gfn)*)? (&" tables" (ppLine colGt gtable)*)? (&" looks" (ppLine colGt glook)*)? : command
syntax (docComment)? "law " ident " of " ident str gst : command
syntax (docComment)? "law " ident noWs "(" ident,* ")" " of " ident gst : command

instance : Lean.Quote Int where
  quote | .ofNat n => Lean.Syntax.mkCApp ``Int.ofNat #[Lean.quote n] | .negSucc n => Lean.Syntax.mkCApp ``Int.negSucc #[Lean.quote n]
open Lean Elab Command Term Meta in
elab_rules : command
  | `($[$_:docComment]? world $w:ident $[closed%$cl]? $[nested%$nw]? where registers $[$rs:greg]* $[fns $[$fs:gfn]*]? $[tables $[$ts:gtable]*]? $[looks $[$ls:glook]*]?) => do
    let str (x : Ident) : TSyntax `term := quote (toString x.getId)
    if nw.isSome && cl.isSome then throwErrorAt w "nested already closes the world. write world name nested where"
    let mut regs : Array (TSyntax `term) := #[]
    for r in rs do
      let `(greg| $a:ident[$is:gsize,*] : $ty:gty $[is $pl:str]? $[lent%$ln]? $[$ck:gclock]?) := r | throwErrorAt r "a register is written  name[places] : numbers"
      if nw.isSome then
        if pl.isSome || ln.isSome then
          throwErrorAt w s!"{a.getId} belongs to the nested cursor. declare it here as a scalar or child pair"
        unless is.getElems.size == 1 do
          throwErrorAt w s!"{a.getId} needs one index in a nested cursor"
        unless (← match ty with
          | `(gty| $_t:ident) => pure true
          | _ => pure false) do
          throwErrorAt w s!"{a.getId} needs a fixed machine type in a nested cursor"
      let mut names : Array (TSyntax `term) := #[]; let mut sizes : Array (TSyntax `term) := #[]; let mut plain := ""
      for i in is.getElems do
        let `(gsize| $x:ident $[< $n:gex]?) := i | throwErrorAt i "a place is a name, or a name and how many there are"
        if nw.isSome then
          let why := s!"{a.getId} needs the literal extent 1 or 2 in a nested cursor"
          let some extent := n | throwErrorAt w why
          let `(gex| $size:num) := extent | throwErrorAt w why
          unless size.getNat == 1 || size.getNat == 2 do throwErrorAt w why
        names := names.push (str x); plain := plain ++ s!"[${x.getId}]"
        if let some n := n then sizes := sizes.push (← `(Ex.c ⟨"", [], [], [], [], false, false⟩ [] (ex! $n)))
      let (ring, type) ← match ty with
        | `(gty| $t:ident) => match machine (toString t.getId) with
          | some (g, c) => pure (← `(Ring.mk $(quote g.lo) $(quote g.m)), c)
          | none => throwErrorAt t "the numbers are i8 i16 i32 i64 u8 u16 u32 u64, or lo ..< hi"
        | `(gty| $[-%$neg]? $a:num ..< $b:num $[as $t]?) =>
          let lo : Int := if neg.isSome then - a.getNat else a.getNat
          let m : Int := b.getNat - lo
          let c := (t.bind fun t => (machine (toString t.getId)).map (·.2)).getD (if m ≤ 2 ^ 30 then "int32_t" else "int64_t")
          pure (← `(Ring.mk $(quote lo) $(quote m)), c)
        | _ => throwErrorAt ty "the numbers are i8 i16 i32 i64 u8 u16 u32 u64, or lo ..< hi"
      let clock ← match ck with
        | some c => match c with
          | `(gclock| struck at $e:gex from $[-%$neg]? $z:num) => let z : Int := if neg.isSome then - z.getNat else z.getNat; `(some ($(quote z), ex! $e))
          | _ => throwErrorAt c "a stamp is written  struck at CLOCK from NUMBER"
        | none => `(none)
      if ln.isSome && (pl.isSome || sizes.size > 0 || names.size != 1) then throwErrorAt w s!"{a.getId} is lent: it is written  name[k] : numbers lent  and is laid where it is borrowed"
      let place : TSyntax `term := match pl with | some p => ⟨p.raw⟩ | none => quote ((if ln.isSome then s!"{a.getId}" else s!"w->{a.getId}") ++ plain)
      let own : TSyntax `term ← if pl.isSome || ln.isSome then `([]) else `([$sizes,*])
      regs := regs.push (← `((Reg.mk $(str a) $ring [$names,*] $clock $(quote type) $place, $own)))
    let mut tabs : Array (TSyntax `term) := #[]
    for t in ts.getD #[] do
      let `(gtable| $a:ident($is:ident,*) is $pl:str $[all $all:str]?) := t | throwErrorAt t "a table is written  name(places) is \"place in c\""
      tabs := tabs.push (← `(Table.mk $(str a) [$(is.getElems.map str),*] $pl $(match all with | some x => (⟨x.raw⟩ : TSyntax `term) | none => quote "")))
    let mut looks : Array (TSyntax `term) := #[]
    for l in ls.getD #[] do
      let `(glook| $a:ident($is:ident,*) is $call:str $[of $rd:ident,*]? makes $mk:ident,*) := l | throwErrorAt l "a look is written  name(arguments) is \"call in c\" of registers makes tables"
      looks := looks.push (← `(Look.mk $(str a) [$(is.getElems.map str),*] $call [$((rd.map (·.getElems)).getD #[] |>.map str),*] [$(mk.getElems.map str),*]))
    let mut fns : Array (TSyntax `term) := #[]
    for f in fs.getD #[] do
      let `(gfn| $a:ident($is:ident,*) = $e:gex) := f | throwErrorAt f "a fn is written  name(what it is given) = what it is worth"
      fns := fns.push (← `(Fn.mk $(str a) [$(is.getElems.map str),*] (ex! $e)))
    elabCommand (← `(def $w : Place := ⟨$(str w), [$regs,*], [$tabs,*], [$looks,*], [$fns,*], $(quote (cl.isSome || nw.isSome)), $(quote nw.isSome)⟩))
    let ty := mkApp (mkConst ``Option [.zero]) (mkConst ``String)
    let why ← liftTermElabM do
      let e ← Term.elabTerm (← `(Place.wrong $w)) (some ty)
      unsafe evalExpr (Option String) ty (← instantiateMVars e)
    if let some m := why then throwErrorAt w m
    if nw.isSome then
      elabCommand (← `(theorem $(mkIdentFrom w (w.getId ++ `cursor_fits)) :
        cursorFits (Place.regs $w) = true := by decide +kernel))

/-- what `law` writes under a name: the step, and its c -/
structure Law where
  name : String
  place : Place
  args : String
  step : St
  named : Bool                                         -- what it is given is named in glean
def Law.print (l : Law) : String := l.step.print l.place l.name l.args
def jstr (s : String) : String := "\"" ++ ((s.replace "\\" "\\\\").replace "\"" "\\\"").replace "\n" "\\n" ++ "\""
def jlist (l : List String) : String := "[" ++ ", ".intercalate l ++ "]"
/-- what a world is, for whoever has to know that all of it was written here: its registers and how they are laid, its laws, and
everything it takes from c that glean did not print. in a closed world that last list is empty, and it could not be otherwise -/
def Place.seal (p : Place) (above : String) (laws : List Law) : String :=
  let regs := p.regs.map fun (r, n) => s!"\{\"name\": {jstr r.name}, \"type\": {jstr r.type}, \"from\": {r.ring.lo}, \"numbers\": {r.ring.m}, \"laid\": {jlist (n.map jstr)}}"
  let foreign := (if above == "" then [] else [above]) ++ (p.regs.filter fun (r, n) => n = [] && !p.lent.contains r.name).map (·.1.place) ++ p.tables.map (·.place) ++ p.looks.map (·.call)
    ++ laws.filterMap (fun l => if l.named then none else some l.args) ++ ((laws.map fun l => p.asks l.step).flatten).eraseDups
  let said := laws.map fun l => s!"\{\"name\": {jstr l.name}, \"given\": {jstr l.args}, \"rungs\": {l.step.rungs}, \"borrows\": {l.step.lends.length}, \"strung\": {(l.step.lends.filter fun (a, s) => s.strung p.decl a && s.back.strung p.decl a).length}, \"asks\": {jlist ((p.asks l.step).map jstr)}}"
  let layout := if p.nested then s!" \"nested\": true, \"cursor_bytes\": {cursorBytes p.regs}," else ""
  s!"\{\"glean\": \"0.8.0\", \"world\": {jstr p.name}, \"closed\": {p.closed},{layout} \"bytes\": {jstr p.bytes},\n \"registers\": {jlist regs},\n \"lent\": {jlist (p.lent.map jstr)},\n \"fns\": {jlist (p.fns.map (jstr ·.name))},\n \"laws\": {jlist said},\n \"foreign\": {jlist (foreign.map jstr)}}"
/-- a whole file of c: what stands above it, the memory, and the laws. asked for its seal, it says what it is instead -/
def speak (above : String) (p : Place) (laws : List Law) : IO Unit := do
  if p.nested then
    if let some m := p.wrong then throw (IO.userError m)
    unless above.isEmpty do throw (IO.userError s!"{p.name} is nested. keep the C preamble empty")
    for l in laws do
      unless l.place.nested && l.place.name == p.name do
        throw (IO.userError s!"{l.name} must belong to the nested world {p.name}")
      if let some m := p.shut l.step l.named then throw (IO.userError m)
  if (← IO.getEnv "GLEAN_SEAL").isSome then IO.println (p.seal above laws)
  else
    let bound := if p.nested then s!"_Static_assert(sizeof({p.name}) <= 4096, \"nested cursor exceeds 4096 bytes\");\n" else ""
    IO.print (head ++ above ++ p.print ++ bound ++ String.join (laws.map Law.print))

open Lean Elab Command Term Meta in
/-- a law under its name: the step, why it is refused if it is, and otherwise its theorems and its c -/
def lawCmd (n w : Ident) (args : TSyntax `term) (named : Bool) (s : TSyntax `gst) : CommandElabM Unit := do
  let said := mkIdentFrom n (n.getId ++ `c)
  let ty := mkApp (mkConst ``Option [.zero]) (mkConst ``String)
  elabCommand (← `(def $n : St := st! $w $s))
  let why ← liftTermElabM do
    let e ← Term.elabTerm (← `(St.loses $w $n)) (some ty)
    unsafe evalExpr (Option String) ty (← instantiateMVars e)
  if let some m := why then throwErrorAt s "this law would lose something\n  {m}"
  let out ← liftTermElabM do
    let e ← Term.elabTerm (← `(Place.shut $w $n $(quote named))) (some ty)
    unsafe evalExpr (Option String) ty (← instantiateMVars e)
  if let some m := out then throwErrorAt s "this law is not of its world\n  {m}"
  elabCommand (← `(theorem $(mkIdentFrom n (n.getId ++ `loses_nothing)) : St.ok (Place.decl $w) $n = true := by decide +kernel))
  elabCommand (← `(theorem $(mkIdentFrom n (n.getId ++ `returns)) (L : Looks) (r : Names) (t : Tables) (v : World) (f : (Place.decl $w).fits v) (h : St.sound (Place.decl $w) L r t $n v) :
    St.run (Place.decl $w) L r t (St.back $n) (St.run (Place.decl $w) L r t $n v) = v := returns _ L $n $(mkIdentFrom n (n.getId ++ `loses_nothing)) r t v f h))
  elabCommand (← `(def $said : Law := ⟨$(quote (toString n.getId)), $w, $args, $n, $(quote named)⟩))
/-- a part: a step under a name, done and undone inside laws. it is checked in every law that does it -/
syntax (docComment)? "part " ident " of " ident gst : command
open Lean Elab Command in
elab_rules : command
  | `($[$_:docComment]? part $n:ident of $w:ident $s:gst) => do elabCommand (← `(def $n : St := st! $w $s))
open Lean Elab Command in
elab_rules : command
  | `($[$_:docComment]? law $n:ident of $w:ident $args:str $s:gst) => lawCmd n w ⟨args.raw⟩ false s
  | `($[$_:docComment]? law $n:ident($ps:ident,*) of $w:ident $s:gst) =>
    lawCmd n w (quote (s!"{w.getId} *w" ++ String.join (ps.getElems.toList.map fun p => s!", int64_t {p.getId}"))) true s

end glean
