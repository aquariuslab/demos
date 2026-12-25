import qbit.state

/-!
# Sparse qbit coordinates

A skipped site has a zero high branch. A shared site has a single child
for both branches. At any finite depth an X gate can run on this form.
Reversing a list of these gates recovers every address and its amplitude.
The proof concerns the decoded state. It abstracts from allocation, node
identities, cache policy and the C implementation.
-/

namespace Nest
open qbit.coordinates
universe u

inductive Tree (A : Type u) : Nat → Type u
  | zero {n} : Tree A n
  | leaf : A → Tree A 0
  | skip {n} : Tree A n → Tree A (n+1)
  | share {n} : Tree A n → Tree A (n+1)
  | fork {n} : Tree A n → Tree A n → Tree A (n+1)

variable {A : Type u} {n : Nat}

def child : Tree A (n+1) → Bool → Tree A n
  | .zero, _ => .zero
  | .skip lo, b => if b then .zero else lo
  | .share t, _ => t
  | .fork lo hi, b => if b then hi else lo

def branches (t : Tree A (n+1)) := (child t false, child t true)

theorem absent (lo : Tree A n) : branches (.skip lo) = (lo, .zero) := rfl

theorem split_fork (lo hi : Tree A n) :
    branches (.fork lo hi) = (lo, hi) := rfl

def read (z : A) : {k : Nat} → Tree A k → address k → A
  | 0, .zero, _ => z
  | 0, .leaf a, _ => a
  | _+1, t, p => read z (child t p.1) p.2

theorem read_zero (z : A) (p : address n) :
    read z (.zero : Tree A n) p = z := by
  induction n with
  | zero => rfl
  | succ n ih => exact ih p.2

theorem absent_high (z : A) (lo : Tree A n) (p : address n) :
    read z (.skip lo) (true, p) = z := read_zero z p

theorem sharing (z : A) (t : Tree A n) :
    read z (.share t) = read z (.fork t t) := by
  funext p
  change Bool × address n at p
  obtain ⟨b, p⟩ := p
  cases b <;> rfl

/-- A path to the gate site. Each step goes through one more outer site. -/
inductive Site : Nat → Type
  | here {k : Nat} : Site (k+1)
  | inner {k : Nat} : Site k → Site (k+1)

def toggle : {k : Nat} → Site k → address k → address k
  | _, .here, p => (!p.1, p.2)
  | _, .inner i, p => (p.1, toggle i p.2)

def descend (f : Tree A n → Tree A n) : Tree A (n+1) → Tree A (n+1)
  | .zero => .zero
  | .skip lo => .skip (f lo)
  | .share t => .share (f t)
  | .fork lo hi => .fork (f lo) (f hi)

def swap : Tree A (n+1) → Tree A (n+1)
  | .zero => .zero
  | .skip lo => .fork .zero lo
  | .share t => .share t
  | .fork lo hi => .fork hi lo

def applyX : {k : Nat} → Site k → Tree A k → Tree A k
  | _, .here => swap
  | _, .inner i => descend (applyX i)

theorem applyX_zero (i : Site n) : applyX i (.zero : Tree A n) = .zero := by
  cases i <;> rfl

theorem shared_step (i : Site n) (t : Tree A n) :
    applyX (.inner i) (.share t) = .share (applyX i t) := rfl

theorem read_X (z : A) (i : Site n) (t : Tree A n) (p : address n) :
    read z (applyX i t) p = read z t (toggle i p) := by
  induction i with
  | @here k =>
    change Bool × address k at p
    obtain ⟨b, p⟩ := p
    cases t <;> cases b <;> rfl
  | @inner k i ih =>
    change Bool × address k at p
    obtain ⟨b, p⟩ := p
    have h : child (descend (applyX i) t) b = applyX i (child t b) := by
      cases t <;> cases b <;> first | rfl | exact (applyX_zero i).symm
    change read z (child (descend (applyX i) t) b) p =
      read z (child t b) (toggle i p)
    rw [h, ih]

def decode (z : A) (t : Tree A n) := split n (read z t)

def flatX (i : Site n) (f : address n → A) (p : address n) := f (toggle i p)

theorem coordinate_X (z : A) (i : Site n) (t : Tree A n) :
    decode z (applyX i t) = gate n (flatX i) (decode z t) := by
  unfold decode gate
  rw [join_split]
  exact congrArg (split n) (funext (read_X z i t))

theorem toggle_twice (i : Site n) (p : address n) : toggle i (toggle i p) = p := by
  induction i with
  | @here k =>
    change Bool × address k at p
    obtain ⟨b, p⟩ := p
    cases b <;> rfl
  | @inner k i ih =>
    change Bool × address k at p
    obtain ⟨b, p⟩ := p
    exact congrArg (fun r => (b, r)) (ih p)

theorem undo_X (z : A) (i : Site n) (t : Tree A n) :
    decode z (applyX i (applyX i t)) = decode z t := by
  rw [coordinate_X, coordinate_X]
  apply qbit.coordinates.rewind
  intro f
  funext p
  unfold flatX
  rw [toggle_twice]

def run (w : List (Site n)) (t : Tree A n) :=
  w.foldl (fun s i => applyX i s) t

theorem undo_word (z : A) (w : List (Site n)) (t : Tree A n) :
    decode z (run w.reverse (run w t)) = decode z t := by
  induction w generalizing t with
  | nil => rfl
  | cons i w ih =>
    rw [List.reverse_cons]
    unfold run
    rw [List.foldl_append]
    change decode z (applyX i (run w.reverse (run w (applyX i t)))) = decode z t
    rw [coordinate_X, ih, ← coordinate_X, undo_X]

theorem recover_reads (z : A) (w : List (Site n)) (t : Tree A n) :
    read z (run w.reverse (run w t)) = read z t := by
  have h := congrArg (join n) (undo_word z w t)
  unfold decode at h
  rw [join_split, join_split] at h
  exact h

#print axioms Nest.absent
#print axioms Nest.split_fork
#print axioms Nest.read_zero
#print axioms Nest.absent_high
#print axioms Nest.sharing
#print axioms Nest.applyX_zero
#print axioms Nest.shared_step
#print axioms Nest.read_X
#print axioms Nest.coordinate_X
#print axioms Nest.toggle_twice
#print axioms Nest.undo_X
#print axioms Nest.undo_word
#print axioms Nest.recover_reads
end Nest
