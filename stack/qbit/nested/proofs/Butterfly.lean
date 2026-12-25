import Init

/-!
# Exact integer laws for a Hadamard pair and the T phase

This file uses unbounded integer arithmetic. A clean pair of work registers
receives the two Hadamard numerators. A caller accounts for the factor
1 / √2 separately. The phase law uses coefficients of 1, ζ, ζ², ζ³ with
ζ⁴ = -1. The pair (squareSum, mixed) tracks both integer components
of the squared modulus.
The scope is the register algebra. Machine bounds, code generation and
complex amplitude decoding require separate checks.
-/

namespace Butterfly

abbrev Quad := Int × Int × Int × Int

/-- Fill the work pair, subtract the recovered inputs, and exchange pairs. -/
def forward : Quad → Quad
  | (x, y, u, v) =>
    let p := u + (x + y)
    let q := v + (x - y)
    (p, q, x - (p + q) / 2, y - (p - q) / 2)

/-- Exchange back, recover the inputs, and undo the work pair updates. -/
def backward : Quad → Quad
  | (p, q, r, s) =>
    let x := r + (p + q) / 2
    let y := s + (p - q) / 2
    (x, y, p - (x + y), q - (x - y))

theorem backward_forward (z : Quad) : backward (forward z) = z := by
  obtain ⟨x, y, u, v⟩ := z
  simp only [forward, backward, Int.sub_add_cancel, Int.add_sub_cancel]

theorem forward_backward (z : Quad) : forward (backward z) = z := by
  obtain ⟨p, q, r, s⟩ := z
  simp only [forward, backward, Int.sub_add_cancel, Int.add_sub_cancel]

theorem sum_pair (x y : Int) : (x + y) + (x - y) = 2 * x := by
  rw [Int.add_assoc, Int.add_comm y (x - y), Int.sub_add_cancel, Int.two_mul]

theorem diff_pair (x y : Int) : (x + y) - (x - y) = 2 * y := by
  rw [Int.add_comm x y, Int.add_sub_assoc, Int.sub_sub_self, Int.two_mul]

theorem clean (x y : Int) :
    forward (x, y, 0, 0) = (x + y, x - y, 0, 0) := by
  simp only [forward, Int.zero_add, sum_pair, diff_pair,
    Int.mul_ediv_cancel_left _ (by decide : (2 : Int) ≠ 0), Int.sub_self]

theorem recover (x y : Int) :
    backward (x + y, x - y, 0, 0) = (x, y, 0, 0) := by
  rw [← clean, backward_forward]

private theorem square (x : Int) : x^2 = x * x := by
  rw [Int.pow_succ, Int.pow_succ, Int.pow_zero, Int.one_mul]

private theorem regroup (a b c d : Int) :
    (a + b) + (c - d) = (a + c) + (b - d) := by
  rw [← Int.add_sub_assoc, ← Int.add_sub_assoc, Int.add_right_comm]

theorem square_sum_doubles (x y : Int) :
    (x + y)^2 + (x - y)^2 = 2 * (x^2 + y^2) := by
  simp only [square]
  rw [Int.add_mul, Int.sub_mul, regroup, ← Int.mul_add, ← Int.mul_sub,
    sum_pair, diff_pair, Int.mul_left_comm x 2 x, Int.mul_left_comm y 2 y,
    ← Int.mul_add]

def squareSum : Quad → Int
  | (a, b, c, d) => a^2 + b^2 + c^2 + d^2

def phase : Quad → Quad
  | (a, b, c, d) => (-d, a, b, c)

theorem phase_square_sum (z : Quad) : squareSum (phase z) = squareSum z := by
  obtain ⟨a, b, c, d⟩ := z
  simp only [phase, squareSum, square, Int.neg_mul_neg]
  rw [Int.add_assoc (d * d + a * a), Int.add_assoc (d * d),
    Int.add_comm (d * d), ← Int.add_assoc (a * a) (b * b) (c * c)]

theorem phase_four (a b c d : Int) :
    phase (phase (phase (phase (a, b, c, d)))) = (-a, -b, -c, -d) := by
  rfl

theorem phase_eight (z : Quad) :
    phase (phase (phase (phase (phase (phase (phase (phase z))))))) = z := by
  obtain ⟨a, b, c, d⟩ := z
  rw [phase_four, phase_four]
  simp

/-- For ζ = exp(iπ/4), the integer pair (squareSum z, mixed z) encodes
    the squared modulus as squareSum z + √2 · mixed z. -/
def mixed : Quad → Int
  | (a, b, c, d) => (a * b + b * c) + (c * d + (-d) * a)

theorem phase_mixed (z : Quad) : mixed (phase z) = mixed z := by
  obtain ⟨a, b, c, d⟩ := z
  simp only [phase, mixed, Int.neg_mul_neg]
  rw [Int.add_assoc (-d * a), Int.add_comm (-d * a),
    ← Int.add_assoc (a * b) (b * c) (c * d), Int.add_assoc (a * b + b * c)]

def plus : Quad → Quad → Quad
  | (a, b, c, d), (e, f, g, h) => (a + e, b + f, c + g, d + h)

def minus : Quad → Quad → Quad
  | (a, b, c, d), (e, f, g, h) => (a - e, b - f, c - g, d - h)

private theorem pair_terms (a b c d : Int) :
    (a + b) + (c + d) = (a + c) + (b + d) := by
  rw [← Int.add_assoc, Int.add_right_comm a b c, Int.add_assoc (a + c)]

private theorem product_sum (x y u v : Int) :
    (x + y) * (u + v) + (x - y) * (u - v) = 2 * (x * u + y * v) := by
  rw [Int.add_mul, Int.sub_mul, regroup, ← Int.mul_add, ← Int.mul_sub,
    sum_pair, diff_pair, Int.mul_left_comm x 2 u, Int.mul_left_comm y 2 v,
    ← Int.mul_add]

private theorem negate_diff (a b : Int) : -(a - b) = -a - -b := by
  rw [Int.sub_eq_add_neg, Int.neg_add, Int.sub_eq_add_neg]

theorem mixed_doubles (x y : Quad) :
    mixed (plus x y) + mixed (minus x y) = 2 * (mixed x + mixed y) := by
  obtain ⟨a, b, c, d⟩ := x
  obtain ⟨e, f, g, h⟩ := y
  simp only [mixed, plus, minus, Int.neg_add, negate_diff]
  rw [pair_terms, pair_terms ((a + e) * (b + f)), pair_terms ((c + g) * (d + h))]
  simp only [product_sum, ← Int.mul_add]
  rw [pair_terms (a * b), pair_terms (c * d), pair_terms (a * b + b * c)]

/-- Match the coefficient of √2 in qbit. -/
theorem mixed_formula (a b c d : Int) :
    mixed (a, b, c, d) = a * (b - d) + c * (b + d) := by
  simp only [mixed, Int.mul_add, Int.sub_eq_add_neg, Int.neg_mul, Int.mul_neg]
  rw [Int.mul_comm c b, Int.mul_comm d a, pair_terms (a * b) (-(a * d)),
    Int.add_comm (-(a * d))]

theorem squareSum_doubles (x y : Quad) :
    squareSum (plus x y) + squareSum (minus x y) = 2 * (squareSum x + squareSum y) := by
  obtain ⟨a, b, c, d⟩ := x
  obtain ⟨e, f, g, h⟩ := y
  simp only [squareSum, plus, minus]
  rw [Int.add_assoc ((a + e)^2 + (b + f)^2), Int.add_assoc ((a - e)^2 + (b - f)^2),
    pair_terms, pair_terms ((a + e)^2), pair_terms ((c + g)^2)]
  simp only [square_sum_doubles, ← Int.mul_add]
  rw [pair_terms (a^2), pair_terms (c^2), pair_terms (a^2 + b^2),
    ← Int.add_assoc (a^2 + b^2), ← Int.add_assoc (e^2 + f^2)]

/-- Both integer components of the squared modulus are invariant under T. -/
theorem phase_norm (z : Quad) :
    (squareSum (phase z), mixed (phase z)) = (squareSum z, mixed z) := by
  rw [phase_square_sum, phase_mixed]

/-- Both components double for the unnormalized pair. -/
theorem pair_norm (x y : Quad) :
    (squareSum (plus x y) + squareSum (minus x y), mixed (plus x y) + mixed (minus x y)) =
    (2 * (squareSum x + squareSum y), 2 * (mixed x + mixed y)) := by
  rw [squareSum_doubles, mixed_doubles]

end Butterfly

#print axioms Butterfly.backward_forward
#print axioms Butterfly.forward_backward
#print axioms Butterfly.sum_pair
#print axioms Butterfly.diff_pair
#print axioms Butterfly.clean
#print axioms Butterfly.recover
#print axioms Butterfly.square_sum_doubles
#print axioms Butterfly.phase_square_sum
#print axioms Butterfly.phase_four
#print axioms Butterfly.phase_eight
#print axioms Butterfly.phase_mixed
#print axioms Butterfly.mixed_doubles
#print axioms Butterfly.mixed_formula
#print axioms Butterfly.squareSum_doubles
#print axioms Butterfly.phase_norm
#print axioms Butterfly.pair_norm
