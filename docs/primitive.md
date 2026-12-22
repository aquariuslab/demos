# demos | mark primitive

the four instruments in demos are water, beach, brot and fluid. each one runs forward and in reverse. the mark gives each instrument one disc and inks two things: the boundary of the four discs' union and the one point they share. both files come from the same geometry, `assets/mark.svg` in #000000 and `assets/mark-dark.svg` in #ffffff, each one even-odd path in a 512 × 512 viewbox.

## discs

```
centres   c_k = (256 + d cos(kπ/2), 256 − d sin(kπ/2)),   k = 0, 1, 2, 3
discs     D_k = { p : |p − c_k| ≤ ρ }
ρ = d     85.75
```

with ρ = d every disc passes through the centre (256, 256). opposite discs, `D_k` and `D_k+2`, touch there and nowhere else, so the centre is the only point all four discs share. the ink reaches d + ρ + 17 = 188.5 from the centre on each axis, which makes it 377 wide.

## ring

the ring is the boundary of `D_0 ∪ D_1 ∪ D_2 ∪ D_3`, drawn at weight 34 with round joins. each disc keeps exactly one semicircle on it, the half that faces away from the centre. the four semicircles stand on the sides of a square of side 2d = 171.5. neighbouring semicircles meet at its corners, at radius d√2 = 121.27, where the boundary folds through 90°. the round joins keep the inner edge of the ring 104.27 from the centre on the diagonals and 154.5 on the axes.

## dot

the dot is a disc of diameter 68, twice the ring weight, centred on the shared point. it stays 70.27 clear of the ring, which is 4.39 px when the mark is drawn at 32 px.

## symmetry

the figure is invariant under the eight symmetries of the square. each of the four reflections, in the two axes and the two diagonals, is an involution: applied twice, it returns every point to itself. the half-turn p → −p exchanges opposite discs and fixes only the centre.

## dimensions

| quantity | value |
|---|---|
| viewbox | 512 × 512 |
| disc radius ρ and centre distance d | 85.75 |
| square under the semicircles | 171.5 |
| arc kept per disc | 180° |
| fold radius | 121.27 |
| fold turn | 90° |
| ring weight | 34 |
| ring inner edge, axes and diagonals | 154.5 and 104.27 |
| dot diameter | 68 |
| ring to dot | 70.27 |
| ink width | 377 |
