namespace qbit.coordinates

universe u
variable {A : Type u}

def address : Nat → Type
  | 0 => Unit
  | n + 1 => Bool × address n

def nested (A : Type u) : Nat → Type u
  | 0 => A
  | n + 1 => nested A n × nested A n

def split : (n : Nat) → (address n → A) → nested A n
  | 0, f => f ()
  | n + 1, f => (split n (fun x => f (false, x)), split n (fun x => f (true, x)))

def join : (n : Nat) → nested A n → (address n → A)
  | 0, t => fun _ => t
  | n + 1, t => fun x => if x.1 then join n t.2 x.2 else join n t.1 x.2

theorem join_split (n : Nat) (f : address n → A) : join n (split n f) = f := by
  induction n with
  | zero => funext x; cases x; rfl
  | succ n ih =>
    funext x
    change Bool × address n at x
    obtain ⟨b, x⟩ := x
    cases b <;> simp [join, split, ih]

theorem split_join (n : Nat) (t : nested A n) : split n (join n t) = t := by
  induction n with
  | zero => rfl
  | succ n ih =>
    change nested A n × nested A n at t
    obtain ⟨l, r⟩ := t
    simp [split, join, ih]
    rfl

def gate (n : Nat) (g : (address n → A) → (address n → A)) (t : nested A n) :=
  split n (g (join n t))

theorem evolve (n : Nat) (g : (address n → A) → (address n → A)) (t : nested A n) :
    join n (gate n g t) = g (join n t) := join_split n _

theorem rewind (n : Nat) (g inv : (address n → A) → (address n → A))
    (h : ∀ f, inv (g f) = f) (t : nested A n) : gate n inv (gate n g t) = t := by
  unfold gate
  rw [join_split, h, split_join]

def splitMatrix (n : Nat) (m : address n → address n → A) : nested (nested A n) n :=
  split n (fun i => split n (m i))

def joinMatrix (n : Nat) (t : nested (nested A n) n) : address n → address n → A :=
  fun i => join n (join n t i)

theorem matrix_recovery (n : Nat) (m : address n → address n → A) :
    joinMatrix n (splitMatrix n m) = m := by
  funext i
  simp [joinMatrix, splitMatrix, join_split]

theorem matrix_roundtrip (n : Nat) (t : nested (nested A n) n) :
    splitMatrix n (joinMatrix n t) = t := by
  simp [splitMatrix, joinMatrix, split_join]

end qbit.coordinates
#print axioms qbit.coordinates.join_split
#print axioms qbit.coordinates.split_join
#print axioms qbit.coordinates.evolve
#print axioms qbit.coordinates.rewind
#print axioms qbit.coordinates.matrix_recovery
#print axioms qbit.coordinates.matrix_roundtrip
