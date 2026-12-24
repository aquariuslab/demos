import glean.step
import qbit.state

/-!
# one boundary, any depth, any date

three things every law of softspace is built from. each is proved here once, for every law there will be.

* `nest`    worlds within worlds, to any depth, laid as qbit lays any state. a law run in each of them is a gate on those
            coordinates, and its way back is the inverse gate
* `ladder`  a date that acts as a rotor is not walked. n dates are crossed in as many rungs as n has ones
* `rotor`   the first of them: a register turned by the same amount at every date
* `sight`   what an observer keeps of a world is a quotient of it. where the quotient has a law of its own, the quotient
            alone is moved, to any date

what a law keeps inside is never erased, so the price of erasure is paid where something crosses the boundary and nowhere
else, however deep the nest and however far the date.
-/

namespace glean
open qbit.coordinates

/-! ### a step, many times -/

/-- a step taken n times -/
def times (f : α → α) : Nat → α → α
  | 0, a => a
  | n + 1, a => f (times f n a)
theorem times_add (f : α → α) (m n : Nat) (a : α) : times f (m + n) a = times f m (times f n a) := by
  induction m with
  | zero => simp [times]
  | succ m ih => rw [Nat.succ_add]; simp [times, ih]

/-! ### sight -/

/-- **sight.** where what an observer keeps is moved by a law of its own, the whole need not be moved to know what he
will keep of it: n steps of the world and then the look is the look and then n steps of what he keeps -/
theorem sight (π : G → Q) (F : G → G) (Fq : Q → Q) (h : ∀ g, π (F g) = Fq (π g)) (n : Nat) (g : G) :
    π (times F n g) = times Fq n (π g) := by
  induction n with
  | zero => rfl
  | succ n ih => simp [times, h, ih]
/-- and whatever he reads at that date, he reads off what he keeps -/
theorem sight_reads (π : G → Q) (F : G → G) (Fq : Q → Q) (D : G → Y) (Dq : Q → Y) (h : ∀ g, π (F g) = Fq (π g))
    (d : ∀ g, D g = Dq (π g)) (n : Nat) (g : G) : D (times F n g) = Dq (times Fq n (π g)) := by rw [d, sight π F Fq h]

/-! ### ladder -/

/-- a ladder lifts when each rung is the rung below it taken twice -/
def lifts (L : Nat → α → α) : Prop := ∀ j a, L (j + 1) a = L j (L j a)
/-- so rung j is the first rung 2^j times -/
theorem rung (L : Nat → α → α) (h : lifts L) : ∀ j a, L j a = times (L 0) (2 ^ j) a := by
  intro j
  induction j with
  | zero => intro a; simp [times]
  | succ j ih => intro a; rw [h j a, ih, ih, ← times_add, Nat.pow_succ, Nat.mul_two]

/-- the rungs n dates are crossed on, from rung j up: one for every one in n -/
def schedule (j n : Nat) : List Nat :=
  if _h : n = 0 then [] else (if n % 2 = 1 then [j] else []) ++ schedule (j + 1) (n / 2)
termination_by n
decreasing_by omega
/-- how many ones n is written with -/
def ones (n : Nat) : Nat := if _h : n = 0 then 0 else n % 2 + ones (n / 2)
termination_by n
decreasing_by omega
/-- n dates crossed on a ladder -/
def cross (L : Nat → α → α) (n : Nat) (a : α) : α := (schedule 0 n).foldl (fun b j => L j b) a

theorem half_odd (p n : Nat) (h : n % 2 = 1) : p * 2 * (n / 2) + p = p * n := by
  have e : n = 2 * (n / 2) + 1 := by omega
  calc p * 2 * (n / 2) + p = p * (2 * (n / 2) + 1) := by rw [Nat.mul_add, Nat.mul_one, Nat.mul_assoc]
    _ = p * n := by rw [← e]
theorem half_even (p n : Nat) (h : ¬ n % 2 = 1) : p * 2 * (n / 2) = p * n := by
  have e : n = 2 * (n / 2) := by omega
  calc p * 2 * (n / 2) = p * (2 * (n / 2)) := by rw [Nat.mul_assoc]
    _ = p * n := by rw [← e]

theorem schedule_times (L : Nat → α → α) (h : lifts L) : ∀ n j a, (schedule j n).foldl (fun b j => L j b) a = times (L 0) (2 ^ j * n) a := by
  intro n
  induction n using Nat.strongRecOn with
  | _ n ih =>
    intro j a
    rw [schedule]
    by_cases z : n = 0
    · simp [z, times]
    · simp only [z, ↓reduceDIte, List.foldl_append]
      have lt : n / 2 < n := by omega
      by_cases o : n % 2 = 1
      · simp only [o, ↓reduceIte, List.foldl_cons, List.foldl_nil]
        rw [ih (n / 2) lt (j + 1) (L j a), rung L h j a, ← times_add, Nat.pow_succ, half_odd _ _ o]
      · simp only [o, ↓reduceIte, List.foldl_nil]
        rw [ih (n / 2) lt (j + 1) a, Nat.pow_succ, half_even _ _ o]
/-- **ladder.** n dates crossed on a ladder that lifts are n dates walked -/
theorem ladder (L : Nat → α → α) (h : lifts L) (n : Nat) (a : α) : cross L n a = times (L 0) n a := by
  have e := schedule_times L h n 0 a
  simpa [cross] using e
/-- and they take one rung for every one in n -/
theorem ladder_rungs : ∀ n j, (schedule j n).length = ones n := by
  intro n
  induction n using Nat.strongRecOn with
  | _ n ih =>
    intro j
    rw [schedule, ones]
    by_cases z : n = 0
    · simp [z]
    · have lt : n / 2 < n := by omega
      by_cases o : n % 2 = 1 <;> simp [z, o, ih (n / 2) lt (j + 1)] <;> omega
/-- which is never more than the digits of n: two to the ones of n is at most n + 1 -/
theorem ones_le : ∀ n, 2 ^ ones n ≤ n + 1 := by
  intro n
  induction n using Nat.strongRecOn with
  | _ n ih =>
    rw [ones]
    by_cases z : n = 0
    · simp [z]
    · have lt : n / 2 < n := by omega
      have q := ih (n / 2) lt
      simp only [z, ↓reduceDIte, Nat.pow_add]
      by_cases o : n % 2 = 1
      · rw [o]; omega
      · have e : n % 2 = 0 := by omega
        rw [e]; omega

/-! ### a rotor -/

/-- a rotor: a register of w bits turned by a at every date. rung j turns it by a·2^j -/
def rotor (a : BitVec w) (j : Nat) (x : BitVec w) : BitVec w := x + a * BitVec.ofNat w (2 ^ j)
/-- each rung of a rotor is the rung below it taken twice -/
theorem rotor_lifts (a : BitVec w) : lifts (rotor a) := by
  intro j x
  simp only [rotor, Nat.pow_succ, Nat.mul_two, BitVec.ofNat_add, BitVec.mul_add, BitVec.add_assoc]
/-- **rotor.** so a rotor is at any date in one rung for every one the date is written with, and it is where walking would
have put it -/
theorem rotor_crossed (a : BitVec w) (n : Nat) (x : BitVec w) : cross (rotor a) n x = times (rotor a 0) n x := ladder _ (rotor_lifts a) n x
/-- and its way back is the rotor of the other sign -/
theorem rotor_back (a : BitVec w) (j : Nat) (x : BitVec w) : rotor (-a) j (rotor a j x) = x := by
  simp only [rotor, BitVec.neg_mul, BitVec.add_neg_eq_sub, BitVec.add_sub_cancel]

/-! ### nest -/

/-- **nest.** worlds within worlds: at depth n there are 2^n of them, each at an address of n bits, laid as qbit lays any
state. a law run in every one of them is a gate on those coordinates, its way back is the inverse gate, and the
coordinates return: at every depth, for every law that loses nothing -/
theorem nest (D : Decl) (L : Looks) (r : Names) (t : Tables) (n : Nat) (s : address n → St) (ok : ∀ x, (s x).ok D = true)
    (v : nested World n) (f : ∀ x, D.fits (join n v x)) (h : ∀ x, (s x).sound D L r t (join n v x)) :
    gate n (fun w x => (s x).back.run D L r t (w x)) (gate n (fun w x => (s x).run D L r t (w x)) v) = v := by
  unfold gate
  rw [join_split]
  show split n (fun x => (s x).back.run D L r t ((s x).run D L r t (join n v x))) = v
  have e : (fun x => (s x).back.run D L r t ((s x).run D L r t (join n v x))) = join n v := by
    funext x; exact returns D L (s x) (ok x) r t (join n v x) (f x) (h x)
  rw [e, split_join]
/-- and while it runs, the nest is the worlds: what the coordinates hold after the gate is each world after its law -/
theorem nest_runs (D : Decl) (L : Looks) (r : Names) (t : Tables) (n : Nat) (s : address n → St) (v : nested World n) :
    join n (gate n (fun w x => (s x).run D L r t (w x)) v) = fun x => (s x).run D L r t (join n v x) := evolve n _ v

end glean
#print axioms glean.sight
#print axioms glean.ladder
#print axioms glean.ladder_rungs
#print axioms glean.ones_le
#print axioms glean.rotor_crossed
#print axioms glean.rotor_back
#print axioms glean.nest
