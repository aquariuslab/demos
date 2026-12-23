/-! smoke: the law of `native/smoke_law.c`, its visits and its registers.

the smoke is held in two films. a date reads one film and moves the other by what it read, so the date is undone by
reading the same film again and taking the same amount away. nothing about the wind is assumed: it may be any function of
the date, of the film it reads and of the hands up to that date. -/

namespace smoke

/-- every coordinate of a film, one integer below its own modulus -/
abbrev film := Nat → Int
def lawful (n x : film) : Prop := ∀ i, 0 ≤ x i ∧ x i < n i

/-- a film moved by an amount, on the torus that covers the box twice -/
def kick (n d x : film) : film := fun i => (x i + d i) % n i
def unkick (n d x : film) : film := fun i => (x i - d i) % n i

theorem kick_lawful (n d x : film) (h : ∀ i, 0 < n i) : lawful n (kick n d x) := fun i =>
  ⟨Int.emod_nonneg _ (by have := h i; omega), Int.emod_lt_of_pos _ (h i)⟩
theorem unkick_lawful (n d x : film) (h : ∀ i, 0 < n i) : lawful n (unkick n d x) := fun i =>
  ⟨Int.emod_nonneg _ (by have := h i; omega), Int.emod_lt_of_pos _ (h i)⟩

theorem unkick_kick (n d x : film) (h : lawful n x) : unkick n d (kick n d x) = x := by
  funext i
  have e : ((x i + d i) % n i - d i) % n i = x i % n i := by rw [Int.sub_emod, Int.emod_emod, ← Int.sub_emod]; congr 1; omega
  simp only [unkick, kick, e]; exact Int.emod_eq_of_lt (h i).1 (h i).2
theorem kick_unkick (n d x : film) (h : lawful n x) : kick n d (unkick n d x) = x := by
  funext i
  have e : ((x i - d i) % n i + d i) % n i = x i % n i := by rw [Int.add_emod, Int.emod_emod, ← Int.add_emod]; congr 1; omega
  simp only [unkick, kick, e]; exact Int.emod_eq_of_lt (h i).1 (h i).2

structure world where
  a : film
  b : film
def ok (n : film) (w : world) : Prop := lawful n w.a ∧ lawful n w.b

/-- one date: an even one reads `a` and moves `b`, an odd one reads `b` and moves `a` -/
def date (n : film) (wind : film → film) (even : Bool) (w : world) : world :=
  if even then ⟨w.a, kick n (wind w.a) w.b⟩ else ⟨kick n (wind w.b) w.a, w.b⟩
def undate (n : film) (wind : film → film) (even : Bool) (w : world) : world :=
  if even then ⟨w.a, unkick n (wind w.a) w.b⟩ else ⟨unkick n (wind w.b) w.a, w.b⟩

theorem date_ok (n : film) (hn : ∀ i, 0 < n i) (wind : film → film) (e : Bool) (w : world) (h : ok n w) : ok n (date n wind e w) := by
  cases e
  · exact ⟨kick_lawful n _ _ hn, h.2⟩
  · exact ⟨h.1, kick_lawful n _ _ hn⟩
theorem undate_date (n : film) (wind : film → film) (e : Bool) (w : world) (h : ok n w) : undate n wind e (date n wind e w) = w := by
  cases e
  · simp only [date, undate, Bool.false_eq_true, ite_false, unkick_kick n _ _ h.1]
  · simp only [date, undate, ite_true, unkick_kick n _ _ h.2]
theorem date_undate (n : film) (wind : film → film) (e : Bool) (w : world) (h : ok n w) : date n wind e (undate n wind e w) = w := by
  cases e
  · simp only [date, undate, Bool.false_eq_true, ite_false, kick_unkick n _ _ h.1]
  · simp only [date, undate, ite_true, kick_unkick n _ _ h.2]

/-- the date is one-to-one and onto, whatever the wind is -/
theorem smoke_date_bijective (n : film) (hn : ∀ i, 0 < n i) (wind : film → film) (e : Bool) :
    (∀ v w, ok n v → ok n w → date n wind e v = date n wind e w → v = w) ∧ (∀ w, ok n w → ∃ v, ok n v ∧ date n wind e v = w) := by
  constructor
  · intro v w hv hw h
    rw [← undate_date n wind e v hv, ← undate_date n wind e w hw, h]
  · intro w hw
    refine ⟨undate n wind e w, ?_, date_undate n wind e w hw⟩
    cases e
    · exact ⟨unkick_lawful n _ _ hn, hw.2⟩
    · exact ⟨hw.1, unkick_lawful n _ _ hn⟩

/-! what the paper and the lips give: at its date a parcel leaves the magazine, in both films by the same amount. the amount
is a function of the date and of the hands and never of a film, so taking it away again is exact. a whole date gives, lets
one film's wind move the other and turns the two about each other. its undoing is the three undone in the other order. -/

def give (n g : film) (w : world) : world := ⟨kick n g w.a, kick n g w.b⟩
def take (n g : film) (w : world) : world := ⟨unkick n g w.a, unkick n g w.b⟩
theorem give_ok (n : film) (hn : ∀ i, 0 < n i) (g : film) (w : world) : ok n (give n g w) :=
  ⟨kick_lawful n _ _ hn, kick_lawful n _ _ hn⟩
theorem take_give (n g : film) (w : world) (h : ok n w) : take n g (give n g w) = w := by
  simp only [take, give, unkick_kick n _ _ h.1, unkick_kick n _ _ h.2]
theorem give_take (n g : film) (w : world) (h : ok n w) : give n g (take n g w) = w := by
  simp only [take, give, kick_unkick n _ _ h.1, kick_unkick n _ _ h.2]

def whole (n g : film) (wind : film → film) (even : Bool) (turn : world → world) (w : world) : world :=
  turn (date n wind even (give n g w))
def unwhole (n g : film) (wind : film → film) (even : Bool) (back : world → world) (w : world) : world :=
  take n g (undate n wind even (back w))
theorem whole_date_returns (n : film) (hn : ∀ i, 0 < n i) (g : film) (wind : film → film) (e : Bool) (turn back : world → world)
    (h : ∀ w, ok n w → back (turn w) = w) (w : world) (hw : ok n w) : unwhole n g wind e back (whole n g wind e turn w) = w := by
  unfold unwhole whole
  rw [h _ (date_ok n hn wind e _ (give_ok n hn g w)), undate_date n wind e _ (give_ok n hn g w), take_give n g w hw]

/-! a visit: the hands are a function of the date, and a date sees the hands up to itself -/

/-- `k` dates out from arrival. the wind of date `t` may read every hand laid at or before `t`. -/
def visit {hand : Type} (n : film) (wind : Nat → (Nat → hand) → film → film) (hands : Nat → hand) (w : world) : Nat → world
  | 0 => w
  | k + 1 => date n (wind k hands) (k % 2 == 0) (visit n wind hands w k)
/-- and `k` dates back from date `k` -/
def unvisit {hand : Type} (n : film) (wind : Nat → (Nat → hand) → film → film) (hands : Nat → hand) (w : world) : Nat → world
  | 0 => w
  | k + 1 => unvisit n wind hands (undate n (wind k hands) (k % 2 == 0) w) k

theorem visit_ok {hand : Type} (n : film) (hn : ∀ i, 0 < n i) (wind : Nat → (Nat → hand) → film → film) (hands : Nat → hand) (w : world) (h : ok n w) (k : Nat) :
    ok n (visit n wind hands w k) := by
  induction k with
  | zero => exact h
  | succ k ih => exact date_ok n hn _ _ _ ih

/-- any visit, of any length, under any hands, returns to arrival -/
theorem smoke_visit_returns {hand : Type} (n : film) (hn : ∀ i, 0 < n i) (wind : Nat → (Nat → hand) → film → film) (hands : Nat → hand) (w : world) (h : ok n w) (k : Nat) :
    unvisit n wind hands (visit n wind hands w k) k = w := by
  induction k with
  | zero => rfl
  | succ k ih =>
    simp only [visit, unvisit]
    rw [undate_date n _ _ _ (visit_ok n hn wind hands w h k)]; exact ih

/-- what a hand does at date `k` or later leaves every date up to `k` as it was, so the past of a visit stands -/
theorem the_past_stands {hand : Type} (n : film) (wind : Nat → (Nat → hand) → film → film)
    (sees : ∀ t f g x, (∀ s, s ≤ t → f s = g s) → wind t f x = wind t g x)
    (f g : Nat → hand) (w : world) (k : Nat) (h : ∀ s, s < k → f s = g s) : visit n wind f w k = visit n wind g w k := by
  induction k with
  | zero => rfl
  | succ k ih =>
    simp only [visit]
    rw [ih (fun s hs => h s (by omega))]
    have e : wind k f = wind k g := by funext x; exact sees k f g x (fun s hs => h s (by omega))
    rw [e]

/-! the turn between the films: their difference is turned by three shears, and their middle stands -/

def shear (f : Int → Int) (p : Int × Int) : Int × Int := (p.1 + f p.2, p.2)
def unshear (f : Int → Int) (p : Int × Int) : Int × Int := (p.1 - f p.2, p.2)
theorem shear_returns (f : Int → Int) (p : Int × Int) : unshear f (shear f p) = p := by
  simp only [shear, unshear]; ext <;> simp <;> omega

/-- the films from their middle and their difference, with any rounding of the half -/
def films (half : Int → Int) (m d : Int) : Int × Int := (m - half d + d, m - half d)
def middle (half : Int → Int) (p : Int × Int) : Int := p.2 + half (p.1 - p.2)
theorem films_middle (half : Int → Int) (m d : Int) : middle half (films half m d) = m ∧ (films half m d).1 - (films half m d).2 = d := by
  have e : m - half d + d - (m - half d) = d := by omega
  constructor
  · show m - half d + half (m - half d + d - (m - half d)) = m
    rw [e]; omega
  · exact e
/-- so the turn moves neither film's middle, and undoes itself through the inverse of whatever it did to the difference -/
theorem turn_keeps_the_middle (half turn : Int → Int) (p : Int × Int) :
    middle half (films half (middle half p) (turn (p.1 - p.2))) = middle half p := (films_middle half _ _).1
theorem turn_returns (half turn back : Int → Int) (h : ∀ d, back (turn d) = d) (p : Int × Int) :
    (let q := films half (middle half p) (turn (p.1 - p.2)); films half (middle half q) (back (q.1 - q.2))) = p := by
  have e := films_middle half (middle half p) (turn (p.1 - p.2))
  simp only [e.1, e.2, h]
  unfold films middle; ext <;> simp <;> omega

/-! the registers -/

/-- a place on the covering torus is a side of the glass and a place in the box, and no two share both -/
def side (w x : Int) : Bool × Int := if x < w then (false, x) else (true, 2 * w - 1 - x)
def unside (w : Int) (p : Bool × Int) : Int := if p.1 then 2 * w - 1 - p.2 else p.2
theorem side_exact (w x : Int) : unside w (side w x) = x := by
  unfold unside side; split <;> simp_all <;> omega
theorem side_in_the_box (w x : Int) (h : 0 ≤ x ∧ x < 2 * w) : 0 ≤ (side w x).2 ∧ (side w x).2 < w := by
  unfold side; split <;> simp_all <;> omega

/-- a bank is an origin and a date, and gives both back -/
theorem bank_exact (o d : Nat) (h : d < 10 ^ 14) : (o * 10 ^ 14 + d) / 10 ^ 14 = o ∧ (o * 10 ^ 14 + d) % 10 ^ 14 = d := by omega
/-- so the sites of two origins are never the same site, and one register carries them all -/
theorem origins_apart (o p d e : Nat) (hd : d < 10 ^ 14) (he : e < 10 ^ 14) (h : o * 10 ^ 14 + d = p * 10 ^ 14 + e) : o = p ∧ d = e := by omega

/-- three circulations of 7,873 steps stand in one offset beside the three sides and the name, and each comes back out -/
theorem circulations_exact (x y z s : Nat) (hx : x < 7873) (hy : y < 7873) (hs : s < 2048) :
    ((x + 7873 * (y + 7873 * z)) * 2048 + s) % 2048 = s ∧ ((x + 7873 * (y + 7873 * z)) * 2048 + s) / 2048 % 7873 = x ∧
    ((x + 7873 * (y + 7873 * z)) * 2048 + s) / 2048 / 7873 % 7873 = y ∧ ((x + 7873 * (y + 7873 * z)) * 2048 + s) / 2048 / 7873 / 7873 = z := by
  have a : ((x + 7873 * (y + 7873 * z)) * 2048 + s) / 2048 = x + 7873 * (y + 7873 * z) := by omega
  have b : (x + 7873 * (y + 7873 * z)) / 7873 = y + 7873 * z := by omega
  refine ⟨by omega, ?_, ?_, ?_⟩
  · rw [a]; omega
  · rw [a, b]; omega
  · rw [a, b]; omega
/-- and the largest of them stands below the radix -/
theorem circulations_fit (x y z s : Nat) (hx : x < 7873) (hy : y < 7873) (hz : z < 7873) (hs : s < 2048) :
    (x + 7873 * (y + 7873 * z)) * 2048 + s < 10 ^ 15 := by omega

/-- what the parcels lay on the chamber is a sum, so the order they are visited in never shows -/
theorem walk_is_free (f : Nat → Int) (l m : List Nat) (h : l.Perm m) : (l.map f).sum = (m.map f).sum := by
  induction h with
  | nil => rfl
  | cons a _ ih => simp [ih]
  | swap a b l => simp; omega
  | trans _ _ ih1 ih2 => exact ih1.trans ih2

/-! the ash: friction is a gear, and nothing it takes is lost -/

/-- the pace keeps `k` parts of `k + 1`. its remainder goes to the heat and the heat's remainder comes back -/
def rub (k : Int) (p : Int × Int) : Int × Int := (p.1 / (k + 1) * k + p.2 % k, p.2 / k * (k + 1) + p.1 % (k + 1))
def unrub (k : Int) (p : Int × Int) : Int × Int := (p.1 / k * (k + 1) + p.2 % (k + 1), p.2 / (k + 1) * k + p.1 % k)
theorem quotient_and_rest (a b m : Int) (h : 0 ≤ b) (g : b < m) : (a * m + b) / m = a ∧ (a * m + b) % m = b := by
  have n : m ≠ 0 := by omega
  constructor
  · rw [Int.add_comm, Int.add_mul_ediv_right _ _ n, Int.ediv_eq_zero_of_lt h g]; omega
  · rw [Int.add_comm, Int.add_mul_emod_self_right, Int.emod_eq_of_lt h g]
theorem friction_returns (k : Int) (h : 0 < k) (p : Int × Int) : unrub k (rub k p) = p := by
  have a := quotient_and_rest (p.1 / (k + 1)) (p.2 % k) k (Int.emod_nonneg _ (by omega)) (Int.emod_lt_of_pos _ h)
  have b := quotient_and_rest (p.2 / k) (p.1 % (k + 1)) (k + 1) (Int.emod_nonneg _ (by omega)) (Int.emod_lt_of_pos _ (by omega))
  unfold unrub rub
  ext
  · simp only [a.1, b.2]; have := Int.mul_ediv_add_emod p.1 (k + 1); rw [Int.mul_comm] at this; exact this
  · simp only [b.1, a.2]; have := Int.mul_ediv_add_emod p.2 k; rw [Int.mul_comm] at this; exact this
/-- so no two grains come to rest the same way: what they were stands in their heat -/
theorem friction_erases_nothing (k : Int) (h : 0 < k) (p q : Int × Int) (e : rub k p = rub k q) : p = q := by
  rw [← friction_returns k h p, ← friction_returns k h q, e]
/-- a grain keeps the step it first struck at, so on the way back that step and no other is undone -/
theorem first_strike_is_known (met now : Nat) (h : met = 0) : (if met = 0 then now else met) = now ∧ ∀ later, now < later → now ≠ later := by
  refine ⟨by simp [h], fun later l => by omega⟩

/-- a push shared over three grains is the whole push -/
theorem shared_push_is_whole (f a b : Int) : (f - a - b) + a + b = f := by omega
/-- a grain is pushed from where they all stand, so the step back finds them there and takes the same push away -/
theorem step_returns (push : Int → Int) (x v : Int) : let v1 := v + push x; let x1 := x + v1; (x1 - v1, v1 - push (x1 - v1)) = (x, v) := by
  simp only [Int.add_sub_cancel]

/-- the dial's circle: the least multiple of four at or above what the accuracy asks -/
theorem bins_multiple_of_four (x : Nat) : (x + 3) / 4 * 4 % 4 = 0 ∧ x ≤ (x + 3) / 4 * 4 ∧ (x + 3) / 4 * 4 < x + 4 := by omega

end smoke

#print axioms smoke.smoke_date_bijective
#print axioms smoke.whole_date_returns
#print axioms smoke.smoke_visit_returns
#print axioms smoke.the_past_stands
#print axioms smoke.shear_returns
#print axioms smoke.turn_keeps_the_middle
#print axioms smoke.turn_returns
#print axioms smoke.side_exact
#print axioms smoke.side_in_the_box
#print axioms smoke.bank_exact
#print axioms smoke.origins_apart
#print axioms smoke.circulations_exact
#print axioms smoke.circulations_fit
#print axioms smoke.walk_is_free
#print axioms smoke.friction_returns
#print axioms smoke.friction_erases_nothing
#print axioms smoke.first_strike_is_known
#print axioms smoke.shared_push_is_whole
#print axioms smoke.step_returns
#print axioms smoke.bins_multiple_of_four
