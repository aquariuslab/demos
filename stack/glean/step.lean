/-!
# a step, written once

a law of the primitive changes a register by what the register itself does not say, or lets two registers change places. so every
step has a way back, and the way back is the same step read from its end. a step is written forward and no other way. its way back
is made from it (`St.back`), a step that would lose anything is refused (`St.ok`), and one theorem stands for all of them
(`returns`). what the numbers of a run have to be for it (`St.sound`) is printed with the c, and counted where the c runs.

a borrowing that is a braid, a reading and the braid's way back is strung (`St.strung`). what it was lent is nothing again by its form
(`strung_nothing`), so the run is asked only what is left (`St.left`), and that is enough for every way back (`returns_left`).

the theorem does not ask what an expression is worth, only what it reads. so it holds for the machine's own arithmetic, whatever
a division rounds to and wherever a product goes round.
-/

namespace glean

/-! ### registers -/

/-- a register holds the `m` whole numbers from `lo` on and goes round -/
structure Ring where
  lo : Int
  m : Int
deriving DecidableEq, Repr, Inhabited

def Ring.fit (t : Ring) (v : Int) : Int := t.lo + (v - t.lo) % t.m

/-- the changes that have a way back whatever they are changed by -/
inductive Act where
  | add | sub | flip | turn
deriving DecidableEq, Repr, Inhabited

def Act.back : Act → Act | .add => .sub | .sub => .add | .flip => .flip | .turn => .turn
def Act.on (t : Ring) : Act → Int → Int → Int
  | .add, v, e => t.fit (v + e) | .sub, v, e => t.fit (v - e) | .turn, v, _ => t.fit (-v)
  | .flip, v, e => t.lo + ((v - t.lo).toNat ^^^ (e % t.m).toNat : Nat)
def Act.may (t : Ring) : Act → Bool | .flip => t.m == (2 ^ t.m.toNat.log2 : Nat) | _ => decide (0 < t.m)

theorem fit_fit (t : Ring) (v : Int) : t.fit (t.fit v) = t.fit v := by
  have h : t.lo + (v - t.lo) % t.m - t.lo = (v - t.lo) % t.m := by omega
  unfold Ring.fit; rw [h, Int.emod_emod]
theorem fit_in (t : Ring) (v : Int) (a : t.lo ≤ v) (b : v < t.lo + t.m) : t.fit v = v := by
  unfold Ring.fit; rw [Int.emod_eq_of_lt (by omega) (by omega)]; omega

theorem act_returns (t : Ring) (o : Act) (v e : Int) (m : o.may t = true) (h : t.fit v = v) : o.back.on t (o.on t v e) e = v := by
  cases o with
  | add =>
      have q : t.lo + (v + e - t.lo) % t.m - e - t.lo = (v + e - t.lo) % t.m - e := by omega
      simp only [Act.back, Act.on]; rw [show t.fit (t.fit (v + e) - e) = t.fit v by unfold Ring.fit; rw [q, Int.emod_sub_emod]; congr 2; omega, h]
  | sub =>
      have q : t.lo + (v - e - t.lo) % t.m + e - t.lo = (v - e - t.lo) % t.m + e := by omega
      simp only [Act.back, Act.on]; rw [show t.fit (t.fit (v - e) + e) = t.fit v by unfold Ring.fit; rw [q, Int.emod_add_emod]; congr 2; omega, h]
  | turn =>
      have q : -(t.lo + (-v - t.lo) % t.m) - t.lo = (-t.lo - t.lo) - (-v - t.lo) % t.m := by omega
      simp only [Act.back, Act.on]; rw [show t.fit (-t.fit (-v)) = t.fit v by unfold Ring.fit; rw [q, Int.sub_emod_emod]; congr 2; omega, h]
  | flip =>
      simp only [Act.may, beq_iff_eq] at m; simp only [Act.back, Act.on]
      generalize t.m.toNat.log2 = k at m
      have p : 0 < t.m := by rw [m]; exact_mod_cast Nat.two_pow_pos k
      have a := Int.emod_nonneg (v - t.lo) (by omega : t.m ≠ 0)
      have b := Int.emod_lt_of_pos (v - t.lo) p
      unfold Ring.fit at h
      have c : (v - t.lo).toNat = (v - t.lo : Int) := by omega
      have d : (t.lo + (((v - t.lo).toNat ^^^ (e % t.m).toNat : Nat) : Int) - t.lo).toNat = (v - t.lo).toNat ^^^ (e % t.m).toNat := by omega
      rw [d, Nat.xor_assoc, Nat.xor_self, Nat.xor_zero, c]; omega
theorem act_fits (t : Ring) (o : Act) (v e : Int) (m : o.may t = true) (h : t.fit v = v) : t.fit (o.on t v e) = o.on t v e := by
  cases o with
  | add | sub | turn => exact fit_fit t _
  | flip =>
      simp only [Act.may, beq_iff_eq] at m; simp only [Act.on]
      generalize t.m.toNat.log2 = k at m
      have p : 0 < t.m := by rw [m]; exact_mod_cast Nat.two_pow_pos k
      have a := Int.emod_nonneg (v - t.lo) (by omega : t.m ≠ 0)
      have b := Int.emod_lt_of_pos (v - t.lo) p
      have a' := Int.emod_nonneg e (by omega : t.m ≠ 0)
      have b' := Int.emod_lt_of_pos e p
      unfold Ring.fit at h
      have q : ((2 ^ k : Nat) : Int) = t.m := m.symm
      have c : (v - t.lo).toNat < 2 ^ k := by omega
      have d : (e % t.m).toNat < 2 ^ k := by omega
      have f := Nat.xor_lt_two_pow c d
      exact fit_in t _ (by omega) (by omega)

/-! ### what may be read -/

/-- a number, a name, a register of the world, or a table: one a look has made, or one that is always there, as `+` is -/
inductive Ex where
  | num (n : Int)
  | var (x : String)
  | at (a : String) (i : List Ex)
  | seen (f : String) (i : List Ex)
deriving Repr, Inhabited, BEq

abbrev World := String → List Int → Int
abbrev Names := String → Int
abbrev Tables := String → List Int → Int

mutual
def Ex.val (r : Names) (t : Tables) (w : World) : Ex → Int
  | .num n => n | .var x => r x | .at a i => w a (vals r t w i) | .seen f i => t f (vals r t w i)
def vals (r : Names) (t : Tables) (w : World) : List Ex → List Int
  | [] => [] | e :: l => e.val r t w :: vals r t w l
end
mutual
def Ex.reads : Ex → List String | .num _ | .var _ => [] | .at a i => a :: readss i | .seen _ i => readss i
def readss : List Ex → List String | [] => [] | e :: l => e.reads ++ readss l
end
mutual
def Ex.names : Ex → List String | .num _ => [] | .var x => [x] | .at _ i | .seen _ i => namess i
def namess : List Ex → List String | [] => [] | e :: l => e.names ++ namess l
end
mutual
def Ex.sees : Ex → List String | .num _ | .var _ => [] | .at _ i => seess i | .seen f i => f :: seess i
def seess : List Ex → List String | [] => [] | e :: l => e.sees ++ seess l
end

mutual
/-- an expression is worth what it reads, and nothing else -/
theorem val_same (r r' : Names) (t t' : Tables) (w w' : World) : (e : Ex) → (∀ a ∈ e.reads, w' a = w a) → (∀ x ∈ e.names, r' x = r x) → (∀ f ∈ e.sees, t' f = t f) →
    e.val r' t' w' = e.val r t w
  | .num _, _, _, _ => rfl
  | .var x, _, n, _ => n x (by simp [Ex.names])
  | .at a i, h, n, s => by simp only [Ex.reads, Ex.names, Ex.sees, List.mem_cons] at h n s; simp only [Ex.val]; rw [vals_same r r' t t' w w' i (fun a m => h a (.inr m)) n s, h a (.inl rfl)]
  | .seen f i, h, n, s => by simp only [Ex.reads, Ex.names, Ex.sees, List.mem_cons] at h n s; simp only [Ex.val]; rw [vals_same r r' t t' w w' i h n (fun a m => s a (.inr m)), s f (.inl rfl)]
theorem vals_same (r r' : Names) (t t' : Tables) (w w' : World) : (l : List Ex) → (∀ a ∈ readss l, w' a = w a) → (∀ x ∈ namess l, r' x = r x) → (∀ f ∈ seess l, t' f = t f) →
    vals r' t' w' l = vals r t w l
  | [], _, _, _ => rfl
  | e :: l, h, n, s => by
      simp only [readss, namess, seess, List.mem_append] at h n s; simp only [vals]
      rw [val_same r r' t t' w w' e (fun a m => h a (.inl m)) (fun a m => n a (.inl m)) (fun a m => s a (.inl m)), vals_same r r' t t' w w' l (fun a m => h a (.inr m)) (fun a m => n a (.inr m)) (fun a m => s a (.inr m))]
end

/-- two places are apart where they give two different numbers in one position -/
def differ : List Ex → List Ex → Bool
  | .num m :: i, .num n :: j => m != n || differ i j | _ :: i, _ :: j => differ i j | _, _ => false
theorem differ_vals (r : Names) (t t' : Tables) (w w' : World) : (i j : List Ex) → differ i j = true → vals r t w i ≠ vals r t' w' j
  | [], _, h | _ :: _, [], h => by simp [differ] at h
  | x :: i, y :: j, h => by
      intro e; simp only [vals, List.cons.injEq] at e
      cases x with
      | num m => cases y with
        | num n => simp only [differ, Bool.or_eq_true, bne_iff_ne, ne_eq] at h; exact h.elim (fun q => q e.1) (fun q => differ_vals r t t' w w' i j q e.2)
        | _ => exact differ_vals r t t' w w' i j h e.2
      | _ => cases y <;> exact differ_vals r t t' w w' i j h e.2
mutual
/-- whether an expression never looks at one place of a register -/
def Ex.clear (a : String) (i : List Ex) : Ex → Bool | .num _ | .var _ => true | .at b j => clears a i j && (b != a || differ i j) | .seen _ j => clears a i j
def clears (a : String) (i : List Ex) : List Ex → Bool | [] => true | e :: l => e.clear a i && clears a i l
end

/-- the world with one place of one register changed -/
def World.put (w : World) (a : String) (i : List Int) (v : Int) : World := fun b => if b = a then fun j => if j = i then v else w a j else w b
theorem put_same (w : World) (a i v) : (w.put a i v) a i = v := by simp [World.put]
theorem put_other (w : World) (a i v b) (h : b ≠ a) : (w.put a i v) b = w b := by simp [World.put, h]
theorem put_near (w : World) (a i v j) (h : j ≠ i) : (w.put a i v) a j = w a j := by simp [World.put, h]
theorem put_put (w : World) (a i u v) : (w.put a i u).put a i v = w.put a i v := by funext b j; simp only [World.put]; grind
theorem put_back (w : World) (a i) : w.put a i (w a i) = w := by
  funext b j; by_cases e : b = a
  · subst e; by_cases d : j = i <;> simp [World.put, d]
  · rw [put_other _ _ _ _ _ e]
theorem put_comm (w : World) (a i u b j v) (h : a ≠ b) : (w.put a i u).put b j v = (w.put b j v).put a i u := by funext c k; simp only [World.put]; grind

mutual
theorem val_clear (r : Names) (t : Tables) (w : World) (a i v) : (e : Ex) → e.clear a i = true → e.val r t (w.put a (vals r t w i) v) = e.val r t w
  | .num _, _ | .var _, _ => rfl
  | .at b j, h => by
      simp only [Ex.clear, Bool.and_eq_true, Bool.or_eq_true, bne_iff_ne, ne_eq] at h; simp only [Ex.val]; rw [vals_clear r t w a i v j h.1]
      by_cases e : b = a
      · subst e; exact put_near _ _ _ _ _ (fun q => (differ_vals r t t w w i j (h.2.resolve_left (fun n => n rfl))) q.symm)
      · rw [put_other _ _ _ _ _ e]
  | .seen f j, h => by simp only [Ex.clear] at h; simp only [Ex.val]; rw [vals_clear r t w a i v j h]
theorem vals_clear (r : Names) (t : Tables) (w : World) (a i v) : (l : List Ex) → clears a i l = true → vals r t (w.put a (vals r t w i) v) l = vals r t w l
  | [], _ => rfl
  | e :: l, h => by simp only [clears, Bool.and_eq_true] at h; simp only [vals]; rw [val_clear r t w a i v e h.1, vals_clear r t w a i v l h.2]
end
/-- two that have changed places twice stand where they stood -/
theorem swap_back (w : World) (a p b q) : let v := (w.put a p (w b q)).put b q (w a p); (v.put a p (v b q)).put b q (v a p) = w := by
  intro v; funext c k; by_cases ab : a = b
  · subst ab; by_cases ca : c = a
    · subst ca; by_cases pq : p = q
      · subst pq; by_cases kp : k = p <;> simp [v, World.put, kp]
      · by_cases kq : k = q
        · subst kq; simp [v, World.put, pq]
        · by_cases kp : k = p <;> simp [v, World.put, pq, kq, kp]
    · simp [v, World.put, ca]
  · have ba : ¬ b = a := fun e => ab e.symm
    by_cases ca : c = a
    · subst ca; by_cases kp : k = p <;> simp [v, World.put, ab, kp]
    · by_cases cb : c = b
      · subst cb; by_cases kq : k = q <;> simp [v, World.put, ab, ba, kq]
      · simp [v, World.put, ca, cb]
def Names.put (r : Names) (x : String) (v : Int) : Names := fun y => if y = x then v else r y
def Names.puts (r : Names) : List String → List Int → Names
  | x :: xs, v :: vs => (r.put x v).puts xs vs | x :: xs, [] => (r.put x 0).puts xs [] | [], _ => r

/-! ### the world a law is about -/

/-- a register: its name, the numbers it goes round in, and, where it is a stamp, what it says before it is struck and the clock
that strikes it, with the names of its places -/
structure Reg where
  name : String
  ring : Ring
  index : List String
  clock : Option (Int × Ex)
  type : String
  place : String
deriving Repr, Inhabited
abbrev Decl := List Reg
def Decl.reg (D : Decl) (a : String) : Reg := (D.find? (·.name == a)).getD ⟨a, ⟨0, 1⟩, [], none, "", ""⟩
def Decl.fits (D : Decl) (w : World) : Prop := ∀ a i, (D.reg a).ring.fit (w a i) = w a i
/-- what the clock of a stamp says at one of its places -/
def Decl.now (D : Decl) (r : Names) (t : Tables) (w : World) (a : String) (i : List Int) : Int :=
  match (D.reg a).clock with | some (_, e) => e.val (r.puts (D.reg a).index i) t w | none => 0
def Decl.before (D : Decl) (a : String) : Int := match (D.reg a).clock with | some (z, _) => z | none => 0
def Decl.clocked (D : Decl) (a : String) : Bool := (D.reg a).clock.isSome
def Decl.reads (D : Decl) (a : String) : List String := match (D.reg a).clock with | some (_, e) => e.reads | none => []
def Decl.names (D : Decl) (a : String) : List String := match (D.reg a).clock with | some (_, e) => e.names.filter (!(D.reg a).index.contains ·) | none => []
def Decl.sees (D : Decl) (a : String) : List String := match (D.reg a).clock with | some (_, e) => e.sees | none => []

/-! ### the boundary of a nested world

A cursor has one place for a scalar or two for the children of a split.
Only the cursor passes the boundary. Its size counts the declared registers.
The generated C checks the actual layout against the same count.
-/
abbrev Layout := List (Reg × List String)

def Reg.octets (r : Reg) : Nat :=
  match r.type with
  | "int8_t" | "uint8_t" => 1
  | "int16_t" | "uint16_t" => 2
  | "int32_t" | "uint32_t" => 4
  | "int64_t" | "uint64_t" => 8
  | _ => 0

def cursorField (field : Reg × List String) : Bool :=
  field.1.index.length == 1 && field.1.octets != 0 &&
    (field.2 == ["1"] || field.2 == ["2"])

def cursorBytes (fields : Layout) : Nat :=
  (fields.map fun (r, sizes) => r.octets * (if sizes == ["2"] then 2 else 1)).sum

def cursorFits (fields : Layout) : Bool :=
  !fields.isEmpty && fields.all cursorField && decide (cursorBytes fields ≤ 4096)

/-- An accepted cursor fits the boundary. Every register is a scalar or a child pair. -/
theorem cursor_bound (fields : Layout) (ok : cursorFits fields = true) :
    cursorBytes fields ≤ 4096 ∧
    ∀ f ∈ fields, f.1.index.length = 1 ∧ (f.2 = ["1"] ∨ f.2 = ["2"]) := by
  simp only [cursorFits, Bool.and_eq_true, List.all_eq_true, decide_eq_true_eq] at ok
  refine ⟨ok.2, ?_⟩
  intro f mem
  have h := ok.1.2 f mem
  simp only [cursorField, Bool.and_eq_true, Bool.or_eq_true, beq_iff_eq] at h
  exact ⟨h.1.1, h.2⟩

/-! ### what may be done -/

inductive St where
  | skip
  | act (o : Act) (a : String) (i : List Ex) (e : Ex)                              -- a[i] += e, -= e, ^= e, or a[i] = -a[i]
  | swap (a : String) (i : List Ex) (b : String) (j : List Ex)                     -- a[i] and b[j] change places
  | trade (a : String) (i : List Ex) (m : Ex) (b : String) (j : List Ex) (n : Ex)  -- a[i] mod m and b[j] mod n change places
  | seq (s t : St)
  | when (c : Ex) (s : St)
  | let (x : String) (e : Ex) (s : St)
  | each (up : Bool) (x : String) (n : Ex) (s : St)
  | once (out : Bool) (a : String) (i : List Ex) (c : Ex) (s : St)                 -- the first time c holds, the stamp a[i] is struck and s is done
  | given (f : String) (args : List Ex) (reads makes : List String) (s : St)       -- with the tables a look makes of what it is handed
  | lend (a : String) (n : Nat) (s : St)                                           -- n places of a that are nothing before and nothing afterwards
deriving Repr, Inhabited

/-- the same step from its end -/
def St.back : St → St
  | .skip => .skip | .act o a i e => .act o.back a i e | .swap a i b j => .swap a i b j | .trade a i m b j n => .trade a i n b j m
  | .seq s t => .seq t.back s.back | .when c s => .when c s.back | .let x e s => .let x e s.back | .each u x n s => .each (!u) x n s.back
  | .once o a i c s => .once (!o) a i c s.back | .given f l rs ts s => .given f l rs ts s.back | .lend a n s => .lend a n s.back
theorem act_back_back (o : Act) : o.back.back = o := by cases o <;> rfl
/-- and the way back of the way back is the step -/
theorem back_back (s : St) : s.back.back = s := by induction s <;> simp_all [St.back, act_back_back]

def St.writes : St → List String
  | .skip => [] | .act _ a _ _ => [a] | .swap a _ b _ | .trade a _ _ b _ _ => [a, b] | .seq s t => s.writes ++ t.writes
  | .when _ s | .let _ _ s | .each _ _ _ s | .given _ _ _ _ s | .lend _ _ s => s.writes | .once _ a _ _ s => a :: s.writes

def apart (l m : List String) : Bool := l.all fun a => !m.contains a
theorem apart_not {l m : List String} (h : apart l m = true) {a} (p : a ∈ m) : a ∉ l := by
  intro q; have := List.all_eq_true.mp h a q; simp_all

/-- whether what a look was handed stands while a step is done: nothing it was handed is changed but a stamp, which reads as unstruck
until its moment is over, and no clock is moved -/
def St.still (D : Decl) (R : List String) : St → Bool
  | .skip => true
  | .act _ a _ _ => !R.contains a && R.all fun b => !(D.reads b).contains a
  | .swap a _ b _ | .trade a _ _ b _ _ => !R.contains a && !R.contains b && R.all fun c => !(D.reads c).contains a && !(D.reads c).contains b
  | .seq s t => s.still D R && t.still D R | .when _ s | .lend _ _ s => s.still D R
  | .let x _ s | .each _ x _ s => s.still D R && R.all fun b => !(D.names b).contains x
  | .once _ a _ _ s => s.still D R && R.all fun b => !(D.reads b).contains a
  | .given _ _ _ ts s => s.still D R && R.all fun b => apart (D.sees b) ts

/-- whether nothing is lost -/
def St.ok (D : Decl) : St → Bool
  | .skip => true
  | .act o a i e => o.may (D.reg a).ring && !(readss i).contains a && e.clear a i
  | .swap a i b j => decide ((D.reg a).ring = (D.reg b).ring) && !(readss i ++ readss j).contains a && !(readss i ++ readss j).contains b
  | .trade a i m b j n => a != b && !(readss i ++ readss j ++ m.reads ++ n.reads).contains a && !(readss i ++ readss j ++ m.reads ++ n.reads).contains b
  | .seq s t => s.ok D && t.ok D | .lend _ _ s => s.ok D
  | .when c s => s.ok D && apart s.writes c.reads
  | .let _ e s => s.ok D && apart s.writes e.reads
  | .each _ _ n s => s.ok D && apart s.writes n.reads
  | .once _ a i _ s => s.ok D && D.clocked a && !s.writes.contains a && !(readss i ++ D.reads a).contains a && apart s.writes (readss i ++ D.reads a)
  | .given _ l R ts s => s.ok D && apart s.writes (readss l) && s.still D R && R.all fun b => apart (D.sees b) ts

/-- `n` rounds from the first, or from the last -/
def rounds (f : Int → World → World) : Bool → Nat → World → World
  | _, 0, w => w
  | true, n + 1, w => f n (rounds f true n w)
  | false, n + 1, w => rounds f false n (f n w)

/-- something that is so of every round, where the rounds before it have left the world -/
def all_rounds (P : Int → World → Prop) (f : Int → World → World) : Bool → Nat → World → Prop
  | _, 0, _ => True
  | true, n + 1, w => all_rounds P f true n w ∧ P n (rounds f true n w)
  | false, n + 1, w => P n w ∧ all_rounds P f false n (f n w)

def rests (x m y n : Int) : Int × Int := (x / m * n + y % n, y / n * m + x % m)
theorem rests_return (x m y n : Int) (hm : 0 < m) (hn : 0 < n) : rests (rests x m y n).1 n (rests x m y n).2 m = (x, y) := by
  have q : ∀ a b k : Int, 0 ≤ b → b < k → (a * k + b) / k = a ∧ (a * k + b) % k = b := by
    intro a b k h g; have z : k ≠ 0 := by omega
    exact ⟨by rw [Int.add_comm, Int.add_mul_ediv_right _ _ z, Int.ediv_eq_zero_of_lt h g]; omega, by rw [Int.add_comm, Int.add_mul_emod_self_right, Int.emod_eq_of_lt h g]⟩
  have a := q (x / m) (y % n) n (Int.emod_nonneg _ (by omega)) (Int.emod_lt_of_pos _ hn)
  have b := q (y / n) (x % m) m (Int.emod_nonneg _ (by omega)) (Int.emod_lt_of_pos _ hm)
  unfold rests; ext
  · simp only [a.1, b.2]; have := Int.mul_ediv_add_emod x m; rw [Int.mul_comm] at this; exact this
  · simp only [b.1, a.2]; have := Int.mul_ediv_add_emod y n; rw [Int.mul_comm] at this; exact this

/-- a look: from its arguments and what it is handed, tables -/
abbrev Looks := String → List Int → World → Tables
/-- what a look is handed: the registers it names and no other. a stamp that its part of the step strikes reads as if this very moment had
not struck it yet -/
def handed (D : Decl) (r : Names) (t : Tables) (w : World) (R S : List String) : World := fun a i =>
  if a ∈ R then if a ∈ S ∧ D.clocked a = true ∧ w a i = D.now r t w a i then D.before a else w a i else 0
def Tables.with (t : Tables) (ts : List String) (u : Tables) : Tables := fun f => if f ∈ ts then u f else t f

def St.run (D : Decl) (L : Looks) (r : Names) (t : Tables) : St → World → World
  | .skip, w => w
  | .act o a i e, w => let p := vals r t w i; w.put a p (o.on (D.reg a).ring (w a p) (e.val r t w))
  | .swap a i b j, w => let p := vals r t w i; let q := vals r t w j; (w.put a p (w b q)).put b q (w a p)
  | .trade a i m b j n, w => let p := vals r t w i; let q := vals r t w j; let z := rests (w a p) (m.val r t w) (w b q) (n.val r t w); (w.put a p z.1).put b q z.2
  | .seq s u, w => u.run D L r t (s.run D L r t w)
  | .when c s, w => if c.val r t w ≠ 0 then s.run D L r t w else w
  | .let x e s, w => s.run D L (r.put x (e.val r t w)) t w
  | .each u x n s, w => rounds (fun k v => s.run D L (r.put x k) t v) u (n.val r t w).toNat w
  | .once true a i c s, w => let p := vals r t w i; if w a p = D.before a ∧ c.val r t w ≠ 0 then s.run D L r t (w.put a p (D.now r t w a p)) else w
  | .once false a i _ s, w => let p := vals r t w i; if w a p = D.now r t w a p then (s.run D L r t w).put a p (D.before a) else w
  | .given f l R ts s, w => s.run D L r (t.with ts (L f (vals r t w l) (handed D r t w R s.writes))) w
  | .lend _ _ s, w => s.run D L r t w

/-- what the numbers of a run have to be: what two registers trade is counted in ones and stays in the numbers they hold, a stamp is struck by a
moment it can say, that is not the one it says, and what was lent is nothing again. a law may also undo another. a strike is undone where there
was a reason for it, and where none is undone there was none -/
def St.sound (D : Decl) (L : Looks) (r : Names) (t : Tables) : St → World → Prop
  | .skip, _ | .act .., _ | .swap .., _ => True
  | .trade a i m b j n, w => let p := vals r t w i; let q := vals r t w j; let z := rests (w a p) (m.val r t w) (w b q) (n.val r t w)
      0 < m.val r t w ∧ 0 < n.val r t w ∧ (D.reg a).ring.fit z.1 = z.1 ∧ (D.reg b).ring.fit z.2 = z.2
  | .seq s u, w => s.sound D L r t w ∧ u.sound D L r t (s.run D L r t w)
  | .when c s, w => c.val r t w ≠ 0 → s.sound D L r t w
  | .let x e s, w => s.sound D L (r.put x (e.val r t w)) t w
  | .each u x n s, w => all_rounds (fun k v => s.sound D L (r.put x k) t v) (fun k v => s.run D L (r.put x k) t v) u (n.val r t w).toNat w
  | .once true a i c s, w => let p := vals r t w i; let now := D.now r t w a p
      now ≠ D.before a ∧ w a p ≠ now ∧ (D.reg a).ring.fit now = now ∧ (w a p = D.before a ∧ c.val r t w ≠ 0 → s.sound D L r t (w.put a p now))
  | .once false a i c s, w => let p := vals r t w i; let now := D.now r t w a p
      now ≠ D.before a ∧ (D.reg a).ring.fit (D.before a) = D.before a ∧ (w a p = now → s.sound D L r t w ∧ c.val r t ((s.run D L r t w).put a p (D.before a)) ≠ 0) ∧ (w a p ≠ now → ¬ (w a p = D.before a ∧ c.val r t w ≠ 0))
  | .given f l R ts s, w => s.sound D L r (t.with ts (L f (vals r t w l) (handed D r t w R s.writes))) w
  | .lend a n s, w => (∀ k : Nat, k < n → w a [(k : Int)] = 0) ∧ s.sound D L r t w ∧ ∀ k : Nat, k < n → s.run D L r t w a [(k : Int)] = 0

/-! ### the way back -/

theorem rounds_keep {P : World → Prop} (f : Int → World → World) (h : ∀ k w, P w → P (f k w)) (u : Bool) (n : Nat) (w : World) (p : P w) : P (rounds f u n w) := by
  induction n generalizing w with
  | zero => cases u <;> exact p
  | succ n ih => cases u
                 · exact ih _ (h _ _ p)
                 · exact h _ _ (ih _ p)

/-- what every round keeps, all of them keep, where the numbers are what they have to be -/
theorem rounds_keep' {P : World → Prop} {Q : Int → World → Prop} (f : Int → World → World) (h : ∀ k w, Q k w → P w → P (f k w)) (u : Bool) (n : Nat) (w : World) (q : all_rounds Q f u n w) (p : P w) : P (rounds f u n w) := by
  induction n generalizing w with
  | zero => cases u <;> exact p
  | succ n ih => cases u
                 · exact ih _ q.2 (h _ _ q.1 p)
                 · exact h _ _ q.2 (ih _ q.1 p)
/-- rounds are undone from the last, or from the first where they were taken from the last -/
theorem rounds_back {P : World → Prop} {Q : Int → World → Prop} (f g : Int → World → World) (keep : ∀ k w, Q k w → P w → P (f k w)) (h : ∀ k w, Q k w → P w → g k (f k w) = w) (u : Bool) (n : Nat) (w : World)
    (q : all_rounds Q f u n w) (p : P w) : rounds g (!u) n (rounds f u n w) = w := by
  induction n generalizing w with
  | zero => cases u <;> rfl
  | succ n ih => cases u
                 · simp only [rounds, Bool.not_false]; have := ih _ q.2 (keep _ _ q.1 p); rw [Bool.not_false] at this; rw [this]; exact h _ _ q.1 p
                 · simp only [rounds, Bool.not_true]; rw [h _ _ q.2 (rounds_keep' f keep true n w q.1 p)]; exact ih _ q.1 p

/-- a step changes what it writes and nothing else -/
theorem run_keeps (D : Decl) (L : Looks) (a : String) (s : St) : a ∉ s.writes → ∀ r t w, s.run D L r t w a = w a := by
  induction s with
  | skip => intros; rfl
  | act o b i e => intro h r t w; simp only [St.writes, List.mem_singleton] at h; exact put_other _ _ _ _ _ h
  | swap b i c j | trade b i m c j n =>
      intro h r t w; simp only [St.writes, List.mem_cons, List.not_mem_nil, or_false, not_or] at h
      simp only [St.run]; rw [put_other _ _ _ _ _ h.2, put_other _ _ _ _ _ h.1]
  | seq s u hs hu => intro h r t w; simp only [St.writes, List.mem_append, not_or] at h; simp only [St.run]; rw [hu h.2, hs h.1]
  | when c s hs => intro h r t w; simp only [St.writes] at h; simp only [St.run]; split <;> simp_all
  | «let» x e s hs => intro h r t w; simp only [St.writes] at h; exact hs h _ _ _
  | each u x n s hs =>
      intro h r t w; simp only [St.writes] at h; simp only [St.run]
      exact rounds_keep (P := fun v => v a = w a) _ (fun k v p => by rw [hs h]; exact p) u _ w rfl
  | once o b i c s hs =>
      intro h r t w; simp only [St.writes, List.mem_cons, not_or] at h
      cases o <;> simp only [St.run] <;> split <;> simp_all [put_other]
  | given f l R ts s hs => intro h r t w; simp only [St.writes] at h; exact hs h _ _ _
  | lend b n s hs => intro h r t w; exact hs h _ _ _

/-- what a step does not write is worth afterwards what it was worth before -/
theorem val_run (D : Decl) (L : Looks) (r r' : Names) (t t' : Tables) (s : St) (w : World) (e : Ex) (h : apart s.writes e.reads = true) :
    e.val r t (s.run D L r' t' w) = e.val r t w :=
  val_same r r t t w _ e (fun _ p => run_keeps D L _ s (apart_not h p) r' t' w) (fun _ _ => rfl) (fun _ _ => rfl)
theorem vals_run (D : Decl) (L : Looks) (r r' : Names) (t t' : Tables) (s : St) (w : World) (l : List Ex) (h : apart s.writes (readss l) = true) :
    vals r t (s.run D L r' t' w) l = vals r t w l :=
  vals_same r r t t w _ l (fun _ p => run_keeps D L _ s (apart_not h p) r' t' w) (fun _ _ => rfl) (fun _ _ => rfl)
theorem val_put (r : Names) (t : Tables) (w : World) (a i v) (e : Ex) (h : a ∉ e.reads) : e.val r t (w.put a i v) = e.val r t w :=
  val_same r r t t w _ e (fun _ p => put_other _ _ _ _ _ (fun q => h (q ▸ p))) (fun _ _ => rfl) (fun _ _ => rfl)
theorem vals_put (r : Names) (t : Tables) (w : World) (a i v) (l : List Ex) (h : a ∉ readss l) : vals r t (w.put a i v) l = vals r t w l :=
  vals_same r r t t w _ l (fun _ p => put_other _ _ _ _ _ (fun q => h (q ▸ p))) (fun _ _ => rfl) (fun _ _ => rfl)

theorem puts_same (r r' : Names) (xs : List String) (vs : List Int) (x : String) (h : x ∉ xs → r' x = r x) : r'.puts xs vs x = r.puts xs vs x := by
  induction xs generalizing r r' vs with
  | nil => exact h (by simp)
  | cons y ys ih =>
      have g : ∀ v, x ∉ ys → (r'.put y v) x = (r.put y v) x := by
        intro v q; by_cases e : x = y
        · simp [Names.put, e]
        · simp only [Names.put, ite_eq_right e]; exact h (by simp [e, q])
      cases vs <;> exact ih _ _ _ (g _)
/-- a clock says the same while nothing it reads is changed -/
theorem now_same (D : Decl) (r r' : Names) (t t' : Tables) (w w' : World) (a i) (h : ∀ b ∈ D.reads a, w' b = w b) (n : ∀ x ∈ D.names a, r' x = r x) (s : ∀ f ∈ D.sees a, t' f = t f) :
    D.now r' t' w' a i = D.now r t w a i := by
  unfold Decl.now; unfold Decl.reads at h; unfold Decl.names at n; unfold Decl.sees at s
  cases k : (D.reg a).clock with
  | none => rfl
  | some c => simp only [k] at h n s ⊢; exact val_same _ _ _ _ _ _ _ h (fun x m => puts_same _ _ _ _ _ (fun q => n x (by simp [m, q]))) s

theorem put_fits (D : Decl) (w : World) (a i v) (h : D.fits w) (g : (D.reg a).ring.fit v = v) : D.fits (w.put a i v) := by
  intro b j; by_cases e : b = a
  · subst e; by_cases d : j = i
    · subst d; rw [put_same]; exact g
    · rw [put_near _ _ _ _ _ d]; exact h _ _
  · rw [put_other _ _ _ _ _ e]; exact h _ _

/-- a step leaves every register in its numbers -/
theorem run_fits (D : Decl) (L : Looks) (s : St) : s.ok D = true → ∀ r t w, D.fits w → s.sound D L r t w → D.fits (s.run D L r t w) := by
  induction s with
  | skip => intro _ r t w f _; exact f
  | act o a i e => intro h r t w f _; simp only [St.ok, Bool.and_eq_true] at h; exact put_fits D _ _ _ _ f (act_fits _ _ _ _ h.1.1 (f _ _))
  | swap a i b j =>
      intro h r t w f _; simp only [St.ok, Bool.and_eq_true, decide_eq_true_eq] at h
      exact put_fits D _ _ _ _ (put_fits D _ _ _ _ f (by rw [h.1.1]; exact f _ _)) (by rw [← h.1.1]; exact f _ _)
  | trade a i m b j n => intro h r t w f p; exact put_fits D _ _ _ _ (put_fits D _ _ _ _ f p.2.2.1) p.2.2.2
  | seq s u hs hu => intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; exact hu h.2 _ _ _ (hs h.1 _ _ _ f p.1) p.2
  | when c s hs => intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; simp only [St.run]; split
                   · next q => exact hs h.1 _ _ _ f (p q)
                   · exact f
  | «let» x e s hs => intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; exact hs h.1 _ _ _ f p
  | each u x n s hs =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; simp only [St.run]
      exact rounds_keep' (P := D.fits) _ (fun k v q g => hs h.1 _ _ _ g q) u _ w p f
  | once o a i c s hs =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; cases o
      · obtain ⟨_, g, p, _⟩ := p; simp only [St.run]; split
        · next q => exact put_fits D _ _ _ _ (hs h.1.1.1.1 _ _ _ f (p q).1) g
        · exact f
      · obtain ⟨_, _, g, p⟩ := p; simp only [St.run]; split
        · next q => exact hs h.1.1.1.1 _ _ _ (put_fits D _ _ _ _ f g) (p q)
        · exact f
  | given f l R ts s hs => intro h r t w g p; simp only [St.ok, Bool.and_eq_true] at h; exact hs h.1.1.1 _ _ _ g p
  | lend a n s hs => intro h r t w f p; exact hs h _ _ _ f p.2.1

theorem writes_back (s : St) (a : String) : a ∈ s.back.writes ↔ a ∈ s.writes := by
  induction s with
  | seq s t hs ht => simp only [St.back, St.writes, List.mem_append, hs, ht]; exact Or.comm
  | when _ _ h | «let» _ _ _ h | each _ _ _ _ h | given _ _ _ _ _ h | lend _ _ _ h => exact h
  | once _ b _ _ _ h => simp only [St.back, St.writes, List.mem_cons, h]
  | _ => exact Iff.rfl

/-- and no clock is moved by it -/
theorem still_reads (D : Decl) (R : List String) (s : St) : s.still D R = true → ∀ a ∈ s.writes, ∀ b ∈ R, a ∉ D.reads b := by
  have list : ∀ {l : List String} {a : String}, (!l.contains a) = true → a ∉ l := by intro l a h; simpa using h
  induction s with
  | skip => intro _ a m; simp [St.writes] at m
  | act o c i e => intro h a m b n; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.writes, List.mem_singleton] at m; subst m; exact list (h.2 b n)
  | swap c i d j | trade c i m' d j n' =>
      intro h a m b n; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.writes, List.mem_cons, List.not_mem_nil, or_false] at m
      rcases m with rfl | rfl
      · exact list (h.2 b n).1
      · exact list (h.2 b n).2
  | seq s u hs hu => intro h a m; simp only [St.still, Bool.and_eq_true] at h; simp only [St.writes, List.mem_append] at m; exact m.elim (hs h.1 a) (hu h.2 a)
  | when c s hs | lend b n s hs => intro h; simp only [St.still] at h; exact hs h
  | «let» x e s hs | each u x k s hs | given f l R' ts s hs => intro h; simp only [St.still, Bool.and_eq_true] at h; exact hs h.1
  | once o c i k s hs =>
      intro h a m b n; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.writes, List.mem_cons] at m
      rcases m with rfl | m
      · exact list (h.2 b n)
      · exact hs h.1 a m b n

/-- what a look was handed stands while its part of the step is done -/
theorem handed_still (D : Decl) (L : Looks) (R S : List String) (s : St) : s.ok D = true → s.still D R = true → (∀ a ∈ s.writes, a ∈ S) → ∀ r r' t t' w, (∀ a ∈ R, ∀ x ∈ D.names a, r' x = r x) → (∀ a ∈ R, ∀ f ∈ D.sees a, t' f = t f) →
    s.sound D L r' t' w → handed D r t (s.run D L r' t' w) R S = handed D r t w R S := by
  have put : ∀ r t (w : World) a i v, a ∉ R → (∀ b ∈ R, a ∉ D.reads b) → handed D r t (w.put a i v) R S = handed D r t w R S := by
    intro r t w a i v h g; funext b j; unfold handed; split
    · next m =>
        have ne : b ≠ a := fun e => h (e ▸ m)
        rw [put_other _ _ _ _ _ ne, now_same D r r t t w (w.put a i v) b j (fun c p => put_other _ _ _ _ _ (fun e => g b m (e ▸ p))) (fun _ _ => rfl) (fun _ _ => rfl)]
    · rfl
  have list : ∀ {l : List String} {a : String}, (!l.contains a) = true → a ∉ l := by intro l a h; simpa using h
  induction s with
  | skip => intros; rfl
  | act o a i e => intro _ h _ r r' t t' w _ _ _; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; exact put _ _ _ _ _ _ (list h.1) (fun b m => list (h.2 b m))
  | swap a i b j | trade a i m b j n =>
      intro _ h _ r r' t t' w _ _ _; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.run]
      rw [put _ _ _ _ _ _ (list h.1.2) (fun c m => list (h.2 c m).2), put _ _ _ _ _ _ (list h.1.1) (fun c m => list (h.2 c m).1)]
  | seq s u hs hu => intro o' h g r r' t t' w n f p; simp only [St.still, St.ok, Bool.and_eq_true] at h o'; simp only [St.run]; rw [hu o'.2 h.2 (fun a m => g a (by simp [St.writes, m])) _ _ _ _ _ n f p.2, hs o'.1 h.1 (fun a m => g a (by simp [St.writes, m])) _ _ _ _ _ n f p.1]
  | when c s hs => intro o' h g r r' t t' w n f p; simp only [St.still] at h; simp only [St.ok, Bool.and_eq_true] at o'; simp only [St.run]; split
                   · next q => exact hs o'.1 h g _ _ _ _ _ n f (p q)
                   · rfl
  | «let» x e s hs =>
      intro o' h g r r' t t' w n f p; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.ok, Bool.and_eq_true] at o'
      exact hs o'.1 h.1 g _ _ _ _ _ (fun a m y q => by rw [Names.put, ite_eq_right (fun e : y = x => list (h.2 a m) (e ▸ q))]; exact n a m y q) f p
  | each u x k s hs =>
      intro o' h g r r' t t' w n f p; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.ok, Bool.and_eq_true] at o'; simp only [St.run]
      exact rounds_keep' (P := fun v => handed D r t v R S = handed D r t w R S) _ (fun k v q e => by
        rw [hs o'.1 h.1 g _ _ _ _ _ (fun a m y q => by rw [Names.put, ite_eq_right (fun e : y = x => list (h.2 a m) (e ▸ q))]; exact n a m y q) f q]; exact e) u _ w p rfl
  | once o a i c s hs =>
      intro o' h g r r' t t' w n f p; have near := still_reads D R s (by simp only [St.still, Bool.and_eq_true] at h; exact h.1)
      simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.ok, Bool.and_eq_true] at o'
      -- what a stamp says now, and what it said before, are the same to a look whose part strikes it
      have same : ∀ (v : World), D.now r' t' w a (vals r' t' w i) ≠ D.before a → (∀ b ∈ R, ∀ j, D.now r t v b j = D.now r t w b j) →
          handed D r t (v.put a (vals r' t' w i) (D.now r' t' w a (vals r' t' w i))) R S = handed D r t (v.put a (vals r' t' w i) (D.before a)) R S := by
        intro v nz near; funext b j; unfold handed; split
        · next m =>
            have clk : ∀ z j, D.now r t (v.put a (vals r' t' w i) z) b j = D.now r t v b j := fun z j =>
              now_same D r r t t v _ b j (fun c p => put_other _ _ _ _ _ (fun e => list (h.2 b m) (e ▸ p))) (fun _ _ => rfl) (fun _ _ => rfl)
            rw [clk, clk]
            by_cases e : b = a
            · subst e
              by_cases d : j = vals r' t' w i
              · subst d; have z := now_same D r r' t t' w w b (vals r' t' w i) (fun _ _ => rfl) (n b m) (f b m)
                have c : D.clocked b = true := by
                  cases k : (D.reg b).clock with
                  | none => exact absurd (by simp [Decl.now, Decl.before, k]) nz
                  | some _ => simp [Decl.clocked, k]
                rw [put_same, put_same, near b m, z, ite_eq_left ⟨g b (by simp [St.writes]), c, rfl⟩]; split <;> rfl
              · rw [put_near _ _ _ _ _ d, put_near _ _ _ _ _ d]
            · rw [put_other _ _ _ _ _ e, put_other _ _ _ _ _ e]
        · rfl
      cases o
      · obtain ⟨nz, _, p, _⟩ := p; simp only [St.run]; split
        · next q =>
            have still := hs o'.1.1.1.1 h.1 (fun b m => g b (by simp [St.writes, m])) r r' t t' w n f (p q).1
            rw [← same _ nz (fun b m j => now_same D r r t t w _ b j (fun c k => run_keeps D L c s (fun e => near c e b m k) _ _ _) (fun _ _ => rfl) (fun _ _ => rfl)), ← q,
              ← run_keeps D L a s (list o'.1.1.2) r' t' w, put_back]; exact still
        · rfl
      · obtain ⟨nz, _, _, p⟩ := p; simp only [St.run]; split
        · next q =>
            rw [hs o'.1.1.1.1 h.1 (fun b m => g b (by simp [St.writes, m])) _ _ _ _ _ n f (p q), same w nz (fun _ _ _ => rfl), ← q.1, put_back]
        · rfl
  | given g l S ts s hs =>
      intro o' h g r r' t t' w n f p; simp only [St.still, Bool.and_eq_true, List.all_eq_true] at h; simp only [St.ok, Bool.and_eq_true] at o'
      exact hs o'.1.1.1 h.1 g _ _ _ _ _ n (fun a m y q => by
        have z : y ∉ ts := fun z => apart_not (h.2 a m) z q
        simp only [Tables.with, ite_eq_right z]; exact f a m y q) p
  | lend a n s hs => intro o' h g r r' t t' w n f p; exact hs o' h g _ _ _ _ _ n f p.2.1

/-- **the way back is the step from its end.** it stands for every step that is written, and none of them is proved again -/
theorem returns (D : Decl) (L : Looks) (s : St) : s.ok D = true → ∀ r t w, D.fits w → s.sound D L r t w → s.back.run D L r t (s.run D L r t w) = w := by
  have no : ∀ {l : List String} {a : String}, (!l.contains a) = true → a ∉ l := by intro l a h; simpa using h
  induction s with
  | skip => intros; rfl
  | act o a i e =>
      intro h r t w f _; simp only [St.ok, Bool.and_eq_true] at h
      simp only [St.back, St.run]; rw [vals_put _ _ _ _ _ _ i (no h.1.2), val_clear _ _ _ _ _ _ e h.2, put_same, put_put, act_returns _ _ _ _ h.1.1 (f _ _), put_back]
  | swap a i b j =>
      intro h r t w f _; simp only [St.ok, Bool.and_eq_true] at h; have ga := no h.1.2; have gb := no h.2; simp only [List.mem_append, not_or] at ga gb
      simp only [St.back, St.run]
      rw [vals_put _ _ _ _ _ _ i gb.1, vals_put _ _ _ _ _ _ i ga.1, vals_put _ _ _ _ _ _ j gb.2, vals_put _ _ _ _ _ _ j ga.2]
      exact swap_back w a _ b _
  | trade a i m b j n =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true, bne_iff_ne, ne_eq] at h; have ab := h.1.1; have ga := no h.1.2; have gb := no h.2; simp only [List.mem_append, not_or] at ga gb
      have ba : ¬ b = a := fun e => ab e.symm
      have q := rests_return (w a (vals r t w i)) (m.val r t w) (w b (vals r t w j)) (n.val r t w) p.1 p.2.1
      simp only [St.back, St.run]
      rw [vals_put _ _ _ _ _ _ i gb.1.1.1, vals_put _ _ _ _ _ _ i ga.1.1.1, vals_put _ _ _ _ _ _ j gb.1.1.2, vals_put _ _ _ _ _ _ j ga.1.1.2, val_put _ _ _ _ _ _ m gb.1.2, val_put _ _ _ _ _ _ m ga.1.2,
        val_put _ _ _ _ _ _ n gb.2, val_put _ _ _ _ _ _ n ga.2, put_same, put_other _ b _ _ a ab, put_same, q]
      dsimp only; rw [put_comm _ b _ _ a _ _ ba, put_put, put_put, put_back, put_back]
  | seq s u hs hu =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; simp only [St.back, St.run]
      rw [hu h.2 _ _ _ (run_fits D L s h.1 _ _ _ f p.1) p.2, hs h.1 _ _ _ f p.1]
  | when c s hs =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; simp only [St.back, St.run]
      by_cases k : c.val r t w ≠ 0
      · rw [ite_eq_left k, val_run D L r r t t s w c h.2, ite_eq_left k]; exact hs h.1 _ _ _ f (p k)
      · rw [ite_eq_right k, ite_eq_right k]
  | «let» x e s hs => intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h; simp only [St.back, St.run]; rw [val_run D L r _ t t s w e h.2]; exact hs h.1 _ _ _ f p
  | each u x n s hs =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h
      have same : n.val r t (rounds (fun k v => s.run D L (r.put x k) t v) u (n.val r t w).toNat w) = n.val r t w :=
        rounds_keep (P := fun z => n.val r t z = n.val r t w) _ (fun k z q => by rw [val_run D L r _ t t s z n h.2]; exact q) u _ w rfl
      simp only [St.back, St.run, same]
      exact rounds_back (P := D.fits) (Q := fun k v => s.sound D L (r.put x k) t v) (fun k v => s.run D L (r.put x k) t v) (fun k v => s.back.run D L (r.put x k) t v)
        (fun k v q g => run_fits D L s h.1 _ _ _ g q) (fun k v q g => hs h.1 _ _ _ g q) u _ w p f
  | once o a i c s hs =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h
      obtain ⟨⟨⟨⟨so, _⟩, aw⟩, ai⟩, wi⟩ := h; have aw := no aw; have ai := no ai; simp only [List.mem_append, not_or] at ai
      have wi' : apart s.writes (readss i) = true := by simp only [apart, List.all_eq_true] at wi ⊢; intro x m; have := no (wi x m); simp_all
      have wn : ∀ b ∈ D.reads a, b ∉ s.writes := fun b m => apart_not wi (List.mem_append.mpr (.inr m))
      -- the moment is found again, whatever the stamp says and whatever its part of the step has done
      have moment : ∀ v v', (∀ b, b ∉ s.writes → b ≠ a → v' b = v b) → D.now r t v' a (vals r t w i) = D.now r t v a (vals r t w i) := fun v v' k =>
        now_same D r r t t v v' a _ (fun b m => k b (wn b m) (fun e => ai.2 (e ▸ m))) (fun _ _ => rfl) (fun _ _ => rfl)
      cases o
      · obtain ⟨_, _, p, miss⟩ := p; simp only [St.back, St.run, Bool.not_false]
        by_cases k : w a (vals r t w i) = D.now r t w a (vals r t w i)
        · have z := moment w ((s.run D L r t w).put a (vals r t w i) (D.before a)) (fun b m e => by rw [put_other _ _ _ _ _ e, run_keeps D L b s m])
          rw [ite_eq_left k, vals_put _ _ _ _ _ _ i ai.1, vals_run D L r r t t s _ i wi', put_same, z, ite_eq_left ⟨rfl, (p k).2⟩, put_put, ← k, ← run_keeps D L a s aw r t w, put_back]
          exact hs so _ _ _ f (p k).1
        · rw [ite_eq_right k, ite_eq_right (miss k)]
      · obtain ⟨_, fresh, g, p⟩ := p; simp only [St.back, St.run, Bool.not_true]
        by_cases k : w a (vals r t w i) = D.before a ∧ c.val r t w ≠ 0
        · have z := moment w (s.run D L r t (w.put a (vals r t w i) (D.now r t w a (vals r t w i)))) (fun b m e => by rw [run_keeps D L b s m, put_other _ _ _ _ _ e])
          rw [ite_eq_left k, vals_run D L r r t t s _ i wi', vals_put _ _ _ _ _ _ i ai.1, run_keeps D L a s aw, put_same, z, ite_eq_left rfl]
          rw [hs so _ _ _ (put_fits D w a _ _ f g) (p k), put_put, ← k.1, put_back]
        · rw [ite_eq_right k, ite_eq_right fresh]
  | given g l R ts s hs =>
      intro h r t w f p; simp only [St.ok, Bool.and_eq_true] at h
      simp only [St.back, St.run]
      have same : ∀ w, handed D r t w R s.back.writes = handed D r t w R s.writes := by intro w; funext b j; simp only [handed, writes_back]
      have a := handed_still D L R s.writes s h.1.1.1 h.1.2 (fun _ m => m) r r t (t.with ts (L g (vals r t w l) (handed D r t w R s.writes))) w (fun _ _ _ _ => rfl) (fun b m y q => by
        have z : y ∉ ts := fun z => apart_not (List.all_eq_true.mp h.2 b m) z q
        rw [Tables.with, ite_eq_right z]) p
      rw [vals_run D L r _ t _ s w l h.1.1.2, same, a]; exact hs h.1.1.1 _ _ _ f p
  | lend a n s hs => intro h r t w f p; exact hs h _ _ _ f p.2.1

/-! ### a law said of other registers -/

mutual
def Ex.named (g : String → String) : Ex → Ex | .num n => .num n | .var x => .var (g x) | .at a i => .at (g a) (nameds g i) | .seen f i => .seen (g f) (nameds g i)
def nameds (g : String → String) : List Ex → List Ex | [] => [] | e :: l => e.named g :: nameds g l
end
/-- the same step with other names for its registers, tables and looks. nothing is taken on trust: it is read like any other -/
def St.named (g : String → String) : St → St
  | .skip => .skip | .act o a i e => .act o (g a) (nameds g i) (e.named g) | .swap a i b j => .swap (g a) (nameds g i) (g b) (nameds g j)
  | .trade a i m b j n => .trade (g a) (nameds g i) (m.named g) (g b) (nameds g j) (n.named g) | .seq s t => .seq (s.named g) (t.named g)
  | .when c s => .when (c.named g) (s.named g) | .let x e s => .let (g x) (e.named g) (s.named g) | .each u x n s => .each u (g x) (n.named g) (s.named g)
  | .once o a i c s => .once o (g a) (nameds g i) (c.named g) (s.named g) | .given f l R ts s => .given (g f) (nameds g l) (R.map g) (ts.map g) (s.named g)
  | .lend a n s => .lend (g a) n (s.named g)


/-! ### what is lent comes back

a borrowing is strung when it is a braid, a reading and the braid's way back, and the reading writes nothing the braid reads or
writes. what was lent is then nothing again by the form of the step, and the numbers of a run are asked nothing (`strung_nothing`).
what is left to a run after that (`St.left`) is enough for every way back (`returns_left`). -/

section
mutual
/-- whether two expressions are written alike -/
def Ex.same : Ex → Ex → Bool
  | .num n, .num m => n == m
  | .var x, .var y => x == y
  | .at a i, .at b j => a == b && sames i j
  | .seen f i, .seen g j => f == g && sames i j
  | _, _ => false
def sames : List Ex → List Ex → Bool
  | [], [] => true
  | e :: l, f :: m => e.same f && sames l m
  | _, _ => false
end
mutual
theorem same_eq : (e f : Ex) → e.same f = true → e = f
  | .num n, .num m, h => by simp [Ex.same] at h; simp [h]
  | .var x, .var y, h => by simp [Ex.same] at h; simp [h]
  | .at a i, .at b j, h => by simp [Ex.same] at h; simp [h.1, sames_eq i j h.2]
  | .seen f i, .seen g j, h => by simp [Ex.same] at h; simp [h.1, sames_eq i j h.2]
  | .num _, .var _, h | .num _, .at _ _, h | .num _, .seen _ _, h | .var _, .num _, h | .var _, .at _ _, h | .var _, .seen _ _, h
  | .at _ _, .num _, h | .at _ _, .var _, h | .at _ _, .seen _ _, h | .seen _ _, .num _, h | .seen _ _, .var _, h | .seen _ _, .at _ _, h => by simp [Ex.same] at h
theorem sames_eq : (l m : List Ex) → sames l m = true → l = m
  | [], [], _ => rfl
  | e :: l, f :: m, h => by simp [sames] at h; simp [same_eq e f h.1, sames_eq l m h.2]
  | [], _ :: _, h | _ :: _, [], h => by simp [sames] at h
end
mutual
theorem same_refl : (e : Ex) → e.same e = true
  | .num _ | .var _ => by simp [Ex.same]
  | .at _ i | .seen _ i => by simp [Ex.same, sames_refl i]
theorem sames_refl : (l : List Ex) → sames l l = true
  | [] => rfl
  | e :: l => by simp [sames, same_refl e, sames_refl l]
end
local instance : DecidableEq Ex := fun e f => if h : e.same f = true then isTrue (same_eq e f h) else isFalse fun q => h (q ▸ same_refl e)
deriving instance DecidableEq for St
end

/-- the registers a step is worked out from, besides the ones it writes -/
def St.reads (D : Decl) : St → List String
  | .skip => []
  | .act _ _ i e => readss i ++ e.reads
  | .swap _ i _ j => readss i ++ readss j
  | .trade _ i m _ j n => readss i ++ readss j ++ m.reads ++ n.reads
  | .seq s t => s.reads D ++ t.reads D
  | .when c s => c.reads ++ s.reads D
  | .let _ e s => e.reads ++ s.reads D
  | .each _ _ n s => n.reads ++ s.reads D
  | .once _ a i c s => readss i ++ c.reads ++ D.reads a ++ s.reads D
  | .given _ l R _ s => readss l ++ R ++ R.flatMap D.reads ++ s.reads D
  | .lend _ _ s => s.reads D

theorem put_agree (F : List String) (w w' : World) (a : String) (p : List Int) (v : Int) (h : ∀ b ∈ F, w' b = w b) :
    ∀ b ∈ F, (w'.put a p v) b = (w.put a p v) b := by
  intro b m
  by_cases e : b = a
  · subst e; funext j; simp [World.put, h b m]
  · rw [put_other _ _ _ _ _ e, put_other _ _ _ _ _ e]; exact h b m

theorem rounds_same (F : List String) (f : Int → World → World) (h : ∀ k w w', (∀ a ∈ F, w' a = w a) → ∀ a ∈ F, f k w' a = f k w a) (u : Bool) (n : Nat) :
    ∀ w w', (∀ a ∈ F, w' a = w a) → ∀ a ∈ F, rounds f u n w' a = rounds f u n w a := by
  cases u with
  | true => induction n with
    | zero => intro w w' g; simpa [rounds] using g
    | succ n ih => intro w w' g; simp only [rounds]; exact h n _ _ (ih w w' g)
  | false => induction n with
    | zero => intro w w' g; simpa [rounds] using g
    | succ n ih => intro w w' g; simp only [rounds]; exact ih _ _ (h n w w' g)

/-- a step is worked out from what it reads and what it writes, and from nothing else -/
theorem run_same (D : Decl) (L : Looks) (F : List String) (s : St) : (∀ a ∈ s.reads D ++ s.writes, a ∈ F) →
    ∀ r t w w', (∀ a ∈ F, w' a = w a) → ∀ a ∈ F, s.run D L r t w' a = s.run D L r t w a := by
  induction s with
  | skip => intro _ r t w w' h; simpa [St.run] using h
  | act o a i e =>
      intro sub r t w w' h
      have hi := vals_same r r t t w w' i (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have he := val_same r r t t w w' e (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have ha := h a (sub a (by simp [St.writes]))
      simp only [St.run, hi, he, ha]
      exact put_agree F w w' a _ _ h
  | swap a i b j =>
      intro sub r t w w' h
      have hi := vals_same r r t t w w' i (fun c m => h c (sub c (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have hj := vals_same r r t t w w' j (fun c m => h c (sub c (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have ha := h a (sub a (by simp [St.writes])); have hb := h b (sub b (by simp [St.writes]))
      simp only [St.run, hi, hj, ha, hb]
      exact put_agree F _ _ b _ _ (put_agree F w w' a _ _ h)
  | trade a i m b j n =>
      intro sub r t w w' h
      have hi := vals_same r r t t w w' i (fun c q => h c (sub c (by simp [St.reads, St.writes, q]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have hj := vals_same r r t t w w' j (fun c q => h c (sub c (by simp [St.reads, St.writes, q]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have hm := val_same r r t t w w' m (fun c q => h c (sub c (by simp [St.reads, St.writes, q]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have hn := val_same r r t t w w' n (fun c q => h c (sub c (by simp [St.reads, St.writes, q]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have ha := h a (sub a (by simp [St.writes])); have hb := h b (sub b (by simp [St.writes]))
      simp only [St.run, hi, hj, hm, hn, ha, hb]
      exact put_agree F _ _ b _ _ (put_agree F w w' a _ _ h)
  | seq s u hs hu =>
      intro sub r t w w' h
      simp only [St.run]
      refine hu (fun a m => sub a ?_) r t _ _ (hs (fun a m => sub a ?_) r t w w' h)
      · rcases List.mem_append.mp m with m | m <;> simp [St.reads, St.writes, m]
      · rcases List.mem_append.mp m with m | m <;> simp [St.reads, St.writes, m]
  | when c s hs =>
      intro sub r t w w' h
      have hc := val_same r r t t w w' c (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have ih := hs (fun a m => sub a (by rcases List.mem_append.mp m with m | m <;> simp [St.reads, St.writes, m])) r t w w' h
      simp only [St.run, hc]; split
      · exact ih
      · exact h
  | «let» x e s hs =>
      intro sub r t w w' h
      have he := val_same r r t t w w' e (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      simp only [St.run, he]
      exact hs (fun a m => sub a (by rcases List.mem_append.mp m with m | m <;> simp [St.reads, St.writes, m])) _ t w w' h
  | each u x n s hs =>
      intro sub r t w w' h
      have hn := val_same r r t t w w' n (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      simp only [St.run, hn]
      exact rounds_same F (fun k v => s.run D L (r.put x k) t v) (fun k v v' g => hs (fun a m => sub a (by rcases List.mem_append.mp m with m | m <;> simp [St.reads, St.writes, m])) (r.put x k) t v v' g) u _ w w' h
  | once o a i c s hs =>
      intro sub r t w w' h
      have hi := vals_same r r t t w w' i (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have hc := val_same r r t t w w' c (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have ha := h a (sub a (by simp [St.writes]))
      have hnow : ∀ p, D.now r t w' a p = D.now r t w a p := fun p => now_same D r r t t w w' a p (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have ih := hs (fun b m => sub b (by rcases List.mem_append.mp m with m | m <;> simp [St.reads, St.writes, m]))
      cases o with
      | true =>
          simp only [St.run, hi, hc, ha, hnow]; split
          · exact ih r t _ _ (put_agree F w w' a _ _ h)
          · exact h
      | false =>
          simp only [St.run, hi, ha, hnow]; split
          · exact put_agree F _ _ a _ _ (ih r t w w' h)
          · exact h
  | given f l R ts s hs =>
      intro sub r t w w' h
      have hl := vals_same r r t t w w' l (fun b m => h b (sub b (by simp [St.reads, St.writes, m]))) (fun _ _ => rfl) (fun _ _ => rfl)
      have hh : handed D r t w' R s.writes = handed D r t w R s.writes := by
        funext a i; unfold handed
        by_cases m : a ∈ R
        · have e : w' a = w a := h a (sub a (by simp [St.reads, St.writes, m]))
          have nw := now_same D r r t t w w' a i (fun b q => h b (sub b (by simp only [St.reads, St.writes, List.mem_append, List.mem_flatMap]; exact Or.inl (Or.inl (Or.inr ⟨a, m, q⟩))))) (fun _ _ => rfl) (fun _ _ => rfl)
          simp [m, e, nw]
        · simp [m]
      simp only [St.run, hl, hh]
      exact hs (fun a m => sub a (by rcases List.mem_append.mp m with m | m <;> simp [St.reads, St.writes, m])) r _ w w' h
  | lend a n s hs =>
      intro sub r t w w' h
      exact hs sub r t w w' h

theorem reads_back (D : Decl) (s : St) (a : String) : a ∈ s.back.reads D ↔ a ∈ s.reads D := by
  induction s with
  | trade _ i m _ j n => simp only [St.back, St.reads, List.mem_append]; constructor <;> (intro h; rcases h with ((h | h) | h) | h <;> simp [h])
  | seq s t hs ht => simp only [St.back, St.reads, List.mem_append, hs, ht]; exact Or.comm
  | when _ _ h | «let» _ _ _ h | each _ _ _ _ h | once _ _ _ _ _ h | given _ _ _ _ _ h => simp only [St.back, St.reads, List.mem_append, h]
  | lend _ _ _ h => exact h
  | _ => exact Iff.rfl

/-- the steps of a block, one after another -/
def St.flat : St → List St
  | .skip => [] | .seq s t => s.flat ++ t.flat | s => [s]
/-- steps one after another, as one step -/
def St.all : List St → St | [] => .skip | s :: l => .seq s (St.all l)
def runs (D : Decl) (L : Looks) (r : Names) (t : Tables) : List St → World → World
  | [], w => w | s :: l, w => runs D L r t l (s.run D L r t w)
def sounds (D : Decl) (L : Looks) (r : Names) (t : Tables) : List St → World → Prop
  | [], _ => True | s :: l, w => s.sound D L r t w ∧ sounds D L r t l (s.run D L r t w)

theorem runs_append (D : Decl) (L : Looks) (r : Names) (t : Tables) (l m : List St) (w : World) : runs D L r t (l ++ m) w = runs D L r t m (runs D L r t l w) := by
  induction l generalizing w with
  | nil => rfl
  | cons s l ih => simp only [List.cons_append, runs, ih]
theorem sounds_append (D : Decl) (L : Looks) (r : Names) (t : Tables) (l m : List St) (w : World) :
    sounds D L r t (l ++ m) w ↔ sounds D L r t l w ∧ sounds D L r t m (runs D L r t l w) := by
  induction l generalizing w with
  | nil => simp [sounds, runs]
  | cons s l ih => simp only [List.cons_append, sounds, runs, ih, and_assoc]
theorem run_flat (D : Decl) (L : Looks) (r : Names) (t : Tables) (s : St) (w : World) : s.run D L r t w = runs D L r t s.flat w := by
  induction s generalizing w with
  | skip => rfl
  | seq s u hs hu => simp only [St.run, St.flat, runs_append, hs, hu]
  | _ => rfl
theorem sound_flat (D : Decl) (L : Looks) (r : Names) (t : Tables) (s : St) (w : World) : s.sound D L r t w → sounds D L r t s.flat w := by
  induction s generalizing w with
  | skip => intro _; trivial
  | seq s u hs hu => intro h; simp only [St.sound] at h; simp only [St.flat, sounds_append]; exact ⟨hs w h.1, by rw [← run_flat]; exact hu _ h.2⟩
  | _ => intro h; exact ⟨h, trivial⟩
theorem ok_flat (D : Decl) (s : St) : s.ok D = true → ∀ x ∈ s.flat, x.ok D = true := by
  induction s with
  | skip => intro _ x m; simp [St.flat] at m
  | seq s u hs hu => intro h x m; simp only [St.ok, Bool.and_eq_true] at h; simp only [St.flat, List.mem_append] at m; exact m.elim (hs h.1 x) (hu h.2 x)
  | _ => intro h x m; simp only [St.flat, List.mem_singleton] at m; exact m ▸ h
/-- the way back of a block is its steps from the last to the first, each from its end -/
theorem flat_back (s : St) : s.back.flat = s.flat.reverse.map St.back := by
  induction s with
  | skip => rfl
  | seq s u hs hu => simp only [St.back, St.flat, hs, hu, List.reverse_append, List.map_append]
  | _ => rfl
theorem run_all (D : Decl) (L : Looks) (r : Names) (t : Tables) (l : List St) (w : World) : (St.all l).run D L r t w = runs D L r t l w := by
  induction l generalizing w with
  | nil => rfl
  | cons s l ih => simp only [St.all, St.run, runs, ih]
theorem sound_all (D : Decl) (L : Looks) (r : Names) (t : Tables) (l : List St) (w : World) : sounds D L r t l w → (St.all l).sound D L r t w := by
  induction l generalizing w with
  | nil => intro _; trivial
  | cons s l ih => intro h; exact ⟨h.1, ih _ h.2⟩
theorem ok_all (D : Decl) (l : List St) : (∀ x ∈ l, x.ok D = true) → (St.all l).ok D = true := by
  induction l with
  | nil => intro _; rfl
  | cons s l ih => intro h; simp only [St.all, St.ok, Bool.and_eq_true]; exact ⟨h s (by simp), ih fun x m => h x (by simp [m])⟩
theorem back_all (D : Decl) (L : Looks) (r : Names) (t : Tables) (l : List St) (w : World) : (St.all l).back.run D L r t w = runs D L r t (l.reverse.map St.back) w := by
  induction l generalizing w with
  | nil => rfl
  | cons s l ih => simp only [St.all, St.back, St.run, List.reverse_cons, List.map_append, List.map_cons, List.map_nil, runs_append, runs, ih]
theorem runs_keeps (D : Decl) (L : Looks) (a : String) (l : List St) : (∀ x ∈ l, a ∉ x.writes) → ∀ r t w, runs D L r t l w a = w a := by
  induction l with
  | nil => intros; rfl
  | cons s l ih => intro h r t w; simp only [runs]; rw [ih (fun x m => h x (by simp [m])), run_keeps D L a s (h s (by simp))]
theorem runs_same (D : Decl) (L : Looks) (F : List String) (l : List St) : (∀ x ∈ l, ∀ a ∈ x.reads D ++ x.writes, a ∈ F) →
    ∀ r t w w', (∀ a ∈ F, w' a = w a) → ∀ a ∈ F, runs D L r t l w' a = runs D L r t l w a := by
  induction l with
  | nil => intro _ r t w w' h; exact h
  | cons s l ih => intro sub r t w w' h; simp only [runs]; exact ih (fun x m => sub x (by simp [m])) r t _ _ (run_same D L F s (sub s (by simp)) r t w w' h)

/-- the registers a row of steps reads or writes -/
def marks (D : Decl) (l : List St) : List String := l.flatMap fun x => x.reads D ++ x.writes

/-- whether the first `k` steps of a row are a braid, the last `k` its way back, and the steps between them a reading that writes
nothing the braid reads or writes and leaves `a` alone -/
def strung_at (D : Decl) (a : String) (l : List St) (k : Nat) : Bool :=
  decide ((l.drop k).drop ((l.drop k).length - k) = (l.take k).reverse.map St.back) &&
    ((l.drop k).take ((l.drop k).length - k)).all fun x => apart x.writes (marks D (l.take k)) && !x.writes.contains a

/-- whether a borrowing of `a` is strung -/
def St.strung (D : Decl) (a : String) (s : St) : Bool := (List.range (s.flat.length / 2 + 1)).any (strung_at D a s.flat)

theorem strung_core (D : Decl) (L : Looks) (a : String) (bs rs : List St) : (∀ x ∈ bs, x.ok D = true) →
    (∀ x ∈ rs, apart x.writes (marks D bs) = true ∧ a ∉ x.writes) →
    ∀ r t w, D.fits w → sounds D L r t (bs ++ (rs ++ bs.reverse.map St.back)) w → runs D L r t (bs ++ (rs ++ bs.reverse.map St.back)) w a = w a := by
  intro ok hr r t w fits snd
  rw [sounds_append] at snd
  rw [runs_append, runs_append]
  have ret : runs D L r t (bs.reverse.map St.back) (runs D L r t bs w) = w := by
    have := returns D L (St.all bs) (ok_all D bs ok) r t w fits (sound_all D L r t bs w snd.1)
    rwa [back_all, run_all] at this
  have foot : ∀ x ∈ bs.reverse.map St.back, ∀ c ∈ x.reads D ++ x.writes, c ∈ marks D bs := by
    intro x m c q
    simp only [List.mem_map, List.mem_reverse] at m
    obtain ⟨y, my, rfl⟩ := m
    simp only [marks, List.mem_flatMap]
    refine ⟨y, my, ?_⟩
    rcases List.mem_append.mp q with q | q
    · exact List.mem_append.mpr (Or.inl ((reads_back D y c).mp q))
    · exact List.mem_append.mpr (Or.inr ((writes_back y c).mp q))
  have same : ∀ c ∈ marks D bs, runs D L r t rs (runs D L r t bs w) c = runs D L r t bs w c :=
    fun c m => runs_keeps D L c rs (fun x mx => apart_not (hr x mx).1 m) r t _
  have loc := runs_same D L (marks D bs) (bs.reverse.map St.back) foot r t (runs D L r t bs w) (runs D L r t rs (runs D L r t bs w)) same
  by_cases m : a ∈ marks D bs
  · rw [loc a m, ret]
  · have nb : ∀ x ∈ bs, a ∉ x.writes := fun x mx q => m (by simp only [marks, List.mem_flatMap]; exact ⟨x, mx, List.mem_append.mpr (Or.inr q)⟩)
    have nbb : ∀ x ∈ bs.reverse.map St.back, a ∉ x.writes := by
      intro x mx q; simp only [List.mem_map, List.mem_reverse] at mx; obtain ⟨y, my, rfl⟩ := mx; exact nb y my ((writes_back y a).mp q)
    rw [runs_keeps D L a _ nbb, runs_keeps D L a rs (fun x mx => (hr x mx).2), runs_keeps D L a bs nb]

/-- a strung borrowing leaves what it was lent as it found it -/
theorem strung_keeps (D : Decl) (L : Looks) (a : String) (s : St) : s.ok D = true → s.strung D a = true →
    ∀ r t w, D.fits w → s.sound D L r t w → s.run D L r t w a = w a := by
  intro ok h r t w fits snd
  simp only [St.strung, List.any_eq_true] at h
  obtain ⟨k, _, hk⟩ := h
  simp only [strung_at, Bool.and_eq_true, decide_eq_true_eq, List.all_eq_true] at hk
  obtain ⟨hb, hr⟩ := hk
  have fl := sound_flat D L r t s w snd
  have okf := ok_flat D s ok
  rw [run_flat]
  generalize s.flat = l at hb hr fl okf ⊢
  have hl : l = l.take k ++ ((l.drop k).take ((l.drop k).length - k) ++ (l.take k).reverse.map St.back) := by
    rw [← hb, List.take_append_drop, List.take_append_drop]
  rw [hl] at fl ⊢
  refine strung_core D L a _ _ (fun x m => okf x (List.mem_of_mem_take m)) (fun x m => ?_) r t w fits fl
  have g := hr x m
  exact ⟨g.1, by simpa using g.2⟩

/-- what a strung borrowing was lent is nothing again, whatever the numbers are -/
theorem strung_nothing (D : Decl) (L : Looks) (a : String) (n : Nat) (s : St) (ok : s.ok D = true) (h : s.strung D a = true) (r : Names) (t : Tables) (w : World)
    (fits : D.fits w) (z : ∀ k : Nat, k < n → w a [(k : Int)] = 0) (snd : s.sound D L r t w) : ∀ k : Nat, k < n → s.run D L r t w a [(k : Int)] = 0 :=
  fun k q => by rw [strung_keeps D L a s ok h r t w fits snd]; exact z k q

/-- what is left to the numbers of a run: all that `sound` asks, less what a strung borrowing settles by its form -/
def St.left (D : Decl) (L : Looks) (r : Names) (t : Tables) : St → World → Prop
  | .skip, _ | .act .., _ | .swap .., _ => True
  | .trade a i m b j n, w => let p := vals r t w i; let q := vals r t w j; let z := rests (w a p) (m.val r t w) (w b q) (n.val r t w)
      0 < m.val r t w ∧ 0 < n.val r t w ∧ (D.reg a).ring.fit z.1 = z.1 ∧ (D.reg b).ring.fit z.2 = z.2
  | .seq s u, w => s.left D L r t w ∧ u.left D L r t (s.run D L r t w)
  | .when c s, w => c.val r t w ≠ 0 → s.left D L r t w
  | .let x e s, w => s.left D L (r.put x (e.val r t w)) t w
  | .each u x n s, w => all_rounds (fun k v => s.left D L (r.put x k) t v) (fun k v => s.run D L (r.put x k) t v) u (n.val r t w).toNat w
  | .once true a i c s, w => let p := vals r t w i; let now := D.now r t w a p
      now ≠ D.before a ∧ w a p ≠ now ∧ (D.reg a).ring.fit now = now ∧ (w a p = D.before a ∧ c.val r t w ≠ 0 → s.left D L r t (w.put a p now))
  | .once false a i c s, w => let p := vals r t w i; let now := D.now r t w a p
      now ≠ D.before a ∧ (D.reg a).ring.fit (D.before a) = D.before a ∧ (w a p = now → s.left D L r t w ∧ c.val r t ((s.run D L r t w).put a p (D.before a)) ≠ 0) ∧ (w a p ≠ now → ¬ (w a p = D.before a ∧ c.val r t w ≠ 0))
  | .given f l R ts s, w => s.left D L r (t.with ts (L f (vals r t w l) (handed D r t w R s.writes))) w
  | .lend a n s, w => (∀ k : Nat, k < n → w a [(k : Int)] = 0) ∧ s.left D L r t w ∧ (s.strung D a = true ∨ ∀ k : Nat, k < n → s.run D L r t w a [(k : Int)] = 0)

theorem all_rounds_imp {I : World → Prop} {P Q : Int → World → Prop} (f : Int → World → World) (imp : ∀ k w, I w → P k w → Q k w) (keep : ∀ k w, I w → Q k w → I (f k w)) (u : Bool) (n : Nat) :
    ∀ w, I w → all_rounds P f u n w → all_rounds Q f u n w ∧ I (rounds f u n w) := by
  cases u with
  | true => induction n with
    | zero => intro w i _; exact ⟨trivial, i⟩
    | succ n ih =>
        intro w i h; simp only [all_rounds, rounds] at h ⊢
        obtain ⟨q, j⟩ := ih w i h.1
        have g := imp n _ j h.2
        exact ⟨⟨q, g⟩, keep n _ j g⟩
  | false => induction n with
    | zero => intro w i _; exact ⟨trivial, i⟩
    | succ n ih =>
        intro w i h; simp only [all_rounds, rounds] at h ⊢
        have g := imp n w i h.1
        obtain ⟨q, j⟩ := ih _ (keep n w i g) h.2
        exact ⟨⟨g, q⟩, j⟩

/-- what is left to a run is all that its way back needs -/
theorem left_sound (D : Decl) (L : Looks) (s : St) : s.ok D = true → ∀ r t w, D.fits w → s.left D L r t w → s.sound D L r t w := by
  induction s with
  | skip | act _ _ _ _ | swap _ _ _ _ => intros; trivial
  | trade a i m b j n => intro _ r t w _ h; exact h
  | seq s u hs hu =>
      intro ok r t w fits h
      simp only [St.ok, Bool.and_eq_true] at ok
      have a := hs ok.1 r t w fits h.1
      exact ⟨a, hu ok.2 r t _ (run_fits D L s ok.1 r t w fits a) h.2⟩
  | when c s hs => intro ok r t w fits h; simp only [St.ok, Bool.and_eq_true] at ok; exact fun q => hs ok.1 r t w fits (h q)
  | «let» x e s hs => intro ok r t w fits h; simp only [St.ok, Bool.and_eq_true] at ok; exact hs ok.1 _ t w fits h
  | each u x n s hs =>
      intro ok r t w fits h; simp only [St.ok, Bool.and_eq_true] at ok
      exact (all_rounds_imp (I := D.fits) _ (fun k v f p => hs ok.1 (r.put x k) t v f p) (fun k v f q => run_fits D L s ok.1 (r.put x k) t v f q) u _ w fits h).1
  | once o a i c s hs =>
      intro ok r t w fits h; simp only [St.ok, Bool.and_eq_true] at ok
      cases o with
      | true => exact ⟨h.1, h.2.1, h.2.2.1, fun q => hs ok.1.1.1.1 r t _ (put_fits D w a _ _ fits h.2.2.1) (h.2.2.2 q)⟩
      | false => exact ⟨h.1, h.2.1, fun q => ⟨hs ok.1.1.1.1 r t w fits (h.2.2.1 q).1, (h.2.2.1 q).2⟩, h.2.2.2⟩
  | given f l R ts s hs => intro ok r t w fits h; simp only [St.ok, Bool.and_eq_true] at ok; exact hs ok.1.1.1 r _ w fits h
  | lend a n s hs =>
      intro ok r t w fits h; simp only [St.ok] at ok
      have snd := hs ok r t w fits h.2.1
      exact ⟨h.1, snd, h.2.2.elim (fun g => strung_nothing D L a n s ok g r t w fits h.1 snd) id⟩

/-- every way back, from what is left to the run -/
theorem returns_left (D : Decl) (L : Looks) (s : St) (ok : s.ok D = true) (r : Names) (t : Tables) (w : World) (fits : D.fits w) (h : s.left D L r t w) :
    s.back.run D L r t (s.run D L r t w) = w := returns D L s ok r t w fits (left_sound D L s ok r t w fits h)

end glean

#print axioms glean.cursor_bound
#print axioms glean.returns
#print axioms glean.back_back
#print axioms glean.run_fits
#print axioms glean.handed_still
#print axioms glean.rests_return
#print axioms glean.run_same
#print axioms glean.flat_back
#print axioms glean.strung_nothing
#print axioms glean.left_sound
#print axioms glean.returns_left
