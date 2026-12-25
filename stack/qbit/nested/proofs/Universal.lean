import qbit.state

/-!
# Reversible programs on nested qbit coordinates

At any natural depth n, a state assigns an arbitrary value of type A to
each address. Each instruction supplies two functions on the whole state
and proofs that they cancel in both orders. For unitary instructions the
second function is the adjoint. In the general case it is the inverse.

A program is any finite list of these instructions. The claims concern
exact coordinate semantics. They impose no representation, allocation
bound, or physical cost on an implementation.
-/

namespace Universal
open qbit.coordinates
universe u

abbrev State (A : Type u) (n : Nat) := address n → A

structure Op (A : Type u) (n : Nat) where
  forward : State A n → State A n
  inverse : State A n → State A n
  left : ∀ s, inverse (forward s) = s
  right : ∀ s, forward (inverse s) = s

variable {A : Type u} {n : Nat}

def Op.swap (g : Op A n) : Op A n :=
  ⟨g.inverse, g.forward, g.right, g.left⟩

def adjoint (p : List (Op A n)) : List (Op A n) :=
  p.reverse.map Op.swap

def flat (p : List (Op A n)) (s : State A n) : State A n :=
  p.foldl (fun x g => g.forward x) s

def run (p : List (Op A n)) (t : nested A n) : nested A n :=
  p.foldl (fun x g => gate n g.forward x) t

theorem flat_append (p q : List (Op A n)) (s : State A n) :
    flat (p ++ q) s = flat q (flat p s) := by
  unfold flat
  rw [List.foldl_append]

theorem run_append (p q : List (Op A n)) (t : nested A n) :
    run (p ++ q) t = run q (run p t) := by
  unfold run
  rw [List.foldl_append]

theorem adjoint_append (p q : List (Op A n)) :
    adjoint (p ++ q) = adjoint q ++ adjoint p := by
  unfold adjoint
  rw [List.reverse_append, List.map_append]

theorem adjoint_cons (g : Op A n) (p : List (Op A n)) :
    adjoint (g :: p) = adjoint p ++ [g.swap] :=
  adjoint_append [g] p

theorem adjoint_twice (p : List (Op A n)) :
    adjoint (adjoint p) = p := by
  induction p with
  | nil => rfl
  | cons g p ih =>
    rw [adjoint_cons, adjoint_append, ih]
    rfl

/-- The readout of the nested execution agrees at every address. -/
theorem read_run (p : List (Op A n)) (t : nested A n) :
    join n (run p t) = flat p (join n t) := by
  induction p generalizing t with
  | nil => rfl
  | cons g p ih =>
    change join n (run p (gate n g.forward t)) = flat p (g.forward (join n t))
    rw [ih, evolve]

/-- Lifting a composed program agrees with composing its lifted gates. -/
theorem run_eq_gate (p : List (Op A n)) (t : nested A n) :
    run p t = gate n (flat p) t := by
  unfold gate
  rw [← read_run, split_join]

theorem flat_rewind (p : List (Op A n)) (s : State A n) :
    flat (adjoint p) (flat p s) = s := by
  induction p generalizing s with
  | nil => rfl
  | cons g p ih =>
    rw [adjoint_cons, flat_append]
    change g.inverse (flat (adjoint p) (flat p (g.forward s))) = s
    rw [ih, g.left]

theorem flat_restore (p : List (Op A n)) (s : State A n) :
    flat p (flat (adjoint p) s) = s := by
  have h := flat_rewind (adjoint p) s
  rw [adjoint_twice] at h
  exact h

theorem run_rewind (p : List (Op A n)) (t : nested A n) :
    run (adjoint p) (run p t) = t := by
  rw [run_eq_gate, run_eq_gate]
  exact qbit.coordinates.rewind n (flat p) (flat (adjoint p)) (flat_rewind p) t

theorem run_restore (p : List (Op A n)) (t : nested A n) :
    run p (run (adjoint p) t) = t := by
  rw [run_eq_gate, run_eq_gate]
  exact qbit.coordinates.rewind n (flat (adjoint p)) (flat p) (flat_restore p) t

theorem nested_program (p : List (Op A n)) (s : State A n) :
    join n (run p (split n s)) = flat p s ∧
    run (p ++ adjoint p) (split n s) = split n s ∧
    run (adjoint p ++ p) (split n s) = split n s := by
  rw [read_run, join_split, run_append, run_append, run_rewind, run_restore]
  exact ⟨rfl, rfl, rfl⟩

#print axioms flat_append
#print axioms run_append
#print axioms adjoint_append
#print axioms adjoint_cons
#print axioms adjoint_twice
#print axioms read_run
#print axioms run_eq_gate
#print axioms flat_rewind
#print axioms flat_restore
#print axioms run_rewind
#print axioms run_restore
#print axioms nested_program
end Universal
