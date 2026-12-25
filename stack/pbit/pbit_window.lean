import Std

/-! The stream orders the caller's words. Only one window occupies the pbit
slab at a time. A window and its reverse preserve each absolute address. -/

namespace pbit.window

theorem window_progress (left width : Nat) (pending : 0 < left)
    (positive : 0 < width) (fits : width ≤ 1024) :
    let n := min left width
    0 < n ∧ n ≤ 1024 ∧ left - n < left := by
  dsimp
  omega

theorem window_addresses (total left n k : Nat)
    (within : left ≤ total) (fits : n ≤ left) (localIndex : k < n) :
    let fwd := total - left + k
    let rev := left - n + (n - 1 - k)
    fwd < total ∧ rev < total ∧ rev = total - 1 - fwd := by
  dsimp
  omega

theorem window_order {α : Type} (xs : List α) (n : Nat) :
    xs.take n ++ xs.drop n = xs ∧
    (xs.drop n).reverse ++ (xs.take n).reverse = xs.reverse := by
  exact ⟨List.take_append_drop n xs, by rw [← List.reverse_append, List.take_append_drop]⟩

/-- If each write can be undone, a whole block can be unwound from its end
    for every payload sequence and starting state satisfying this law. -/
theorem window_rewind {State Word : Type}
    (write undo : State → Word → State)
    (step : ∀ s w, undo (write s w) w = s) (xs : List Word) (s : State) :
    xs.reverse.foldl undo (xs.foldl write s) = s := by
  induction xs generalizing s with
  | nil => rfl
  | cons w ws ih => simp only [List.reverse_cons, List.foldl_append,
      List.foldl_cons, List.foldl_nil, ih, step]

#print axioms window_progress
#print axioms window_addresses
#print axioms window_order
#print axioms window_rewind

end pbit.window
