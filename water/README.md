# aquarius water

[![aquarius water](.github/social-preview.jpg)](https://water.aquariuslab.org/)

[Pick up the glass](https://water.aquariuslab.org/). Tilt it until the water pours over the rim. Drop it hard enough and the wall breaks. Run the impact backward.

## What runs

The first reading distinguishes two scales. The default rod model has 2,048 lanes, one million parallel channels per lane and 488,281,250,000,000 sites per channel. Together they give 10²⁴ addressable hard rods. Each channel uses the equal-mass one-dimensional collision law. A discrete difference across sites and channels lets the machine evaluate a sum from its boundary terms. Individual addresses remain queryable.

The water has 8,192 moving parcels. Each carries an equal share of the fill volume. The solver transfers their velocities to a sparse three-dimensional grid, solves for pressure across the cell faces, then returns the change in velocity to each parcel. Close pairs exchange normal impulses. The rod model drives the liquid through the same 2,048 lanes at every scale.

every material address now has a contact in a channel. the four parcels with indices equal modulo 2,048 divide the lane into four equal intervals. the remainder picks a sheet and a site. the probe reads the partner, the packet and the exact impact time in units of 1/2,048 of a half-step. the parcel supplies the moving frame. inside that frame, the x coordinate follows the exact one-dimensional hard-rod flight. the y and z indices select the row. at a row seam the channel continues in the next row’s coordinates. the channel distance is periodic and can differ from the straight-line distance between parcels.

`probeMolecule(id, substep)` observes the two upcoming contact layers in the current parcel frame. valid substeps are 0 through 4096. each half-step takes 2048 of them. at impact the particle keeps its site and takes its partner’s velocity. the contact gives the exact doubled centre `center2`, the material id `partnerMaterial`, and the outgoing velocity `speedAt` at the instant of exchange. a tap and a hold read the same top-face address inside the machine. the native reader preserves its displacement in double precision. light sees the height field after contact and pressure have moved the liquid. rays from both sides use the same surface normal and dielectric reflectance.

Each lane has a steering actuator. Tapping the water also changes an individual packet at the strongest point of circulation. Each displaced packet has its own sheet, lane and origin. Two touches in the same lane can change two different collisions. A later displacement of the same packet replaces its previous value. Zero removes that displacement. An explicit displacement takes precedence where it coincides with the actuator. Each active packet uses 16 bytes, reported as contactBytes separately from the fluid arrays. The visit records the exact XOR for each edit and includes the sparse contacts at block boundaries.

Hold still on the water for 380 ms. The liquid pauses at the selected material address. Slide horizontally to move that one packet by up to 63 units in either direction. Release to apply only that change to the next contact. No splash impulse is applied. Rewind and try a different offset at the same instant. Cancelling a hold restores the earlier playback state.

Tap the glass. Water moves down at the centre of the tap and rises around it. The velocity comes from the stream function in [aquarius A4](https://git.aquariuslab.org/aquariuslab/computer/src/commit/3a0f01d063eda3adc94c593dfb8177f06917e496/paper/lean/Aquarius/EulerClosure.lean). A4 describes steady flow inside an ellipsoid with a slip boundary. Here a smooth cutoff confines that circulation to part of the liquid. The solver measures how much of it is already present and removes it from the numerical smoothing step. Pressure and contact still act on the entire flow.

The [closure test](tests/closure.mjs) checks the analytic pressure at five viscosities, including zero. It also follows a material address through a tap, a pour and reversal. Each of the 8,192 parcels carries a block of addresses. The subaddresses move with that parcel and share its dynamics.

On first load, Web Crypto supplies one 32-bit word per parcel. [pbit](native/pbit/NOTICE) verifies those 32 KiB in four batches and unwinds each batch. The words choose points on the surface and set the initial velocity variance for each parcel mass at an assumed 293.15 K. Reversal uses the same words.

Open the cube to see viscous heat in joules. Two parcels share the energy they lose to normal viscosity. Each parcel also keeps the work it loses to shear as it slides across the table. Rewind restores the reading. A fresh fill starts at zero. The meter excludes glass friction, pressure corrections and the heat of the device.

When glass breaks, the fastest parcel sets the time step for the next frame. Water and shards move together in two to sixteen steps. After the pressure solve, a second calculation checks for places where the water outside the vessel has crowded together. It uses the [density projection method of Kugelstadt and colleagues](https://www.animation.rwth-aachen.de/publication/0566/) as a starting point. Overfilled cells push the surrounding water outward. This correction changes positions and leaves velocities alone.

Two equal flows out of opposite faces of a cell average to zero. The solver keeps the difference between them as well. A parcel on the left moves left and one on the right moves right. The [packing test](tests/packing.mjs) checks this case in 512 separate cells, then repeats it with room between the parcels.

The optical pass samples the current wall shape, water and broken glass at the drawing buffer’s full dimensions. During a pour a local covariance matrix lets a sheet stretch along the flow. At both the front and back waterlines the renderer measures how much of each pixel sits above or below the surface before it combines the two colours.

The browser starts fetching the water program as soon as it reads the head of the page. When it reaches the canvas it can already start compiling the two shaders for the first frame. The renderer compares them with the running build before it draws.

A ray that misses the glass and its reflection can go straight to the room. Inside the glass, the lowest and highest points of the water bound the search for the surface. The upper bound includes the rise at the wall. The [aperture test](tests/aperture.mjs) checks both shaders and follows those bounds as each glass tips and returns upright in reverse.

A narrow stream can fill a long strip of space. The renderer fits a rectangular window around it and sends the occupied slices to the GPU. If the water spreads farther than a single texture can hold, the renderer divides the same grid into overlapping blocks. The [density test](tests/density.mjs) compares every sample in a window with the corresponding block, checks the shared faces and repeats the sequence in reverse.

A ray crossing the water now gets thirteen rounds of refinement between its dry and wet samples. After the glass breaks, each fragment has a tight box around its six corners. A [surface area heuristic](https://www.pbr-book.org/4ed/Primitives_and_Intersection_Acceleration/Bounding_Volume_Hierarchies) groups these boxes for the rays. The separate collision solver keeps its original order, so turning the camera cannot change the impact.

Push the glass sideways and watch the water climb one wall, then the other. For small waves in an upright glass, the solver reads the position and velocity of the water and corrects the pressure response of the lowest sloshing mode. The fill depth and radius set its period. In free fall the correction switches off.

The [cylinder test](tests/slosh.mjs) measures the surface at opposite walls. For radii of 150 and 78 mm, it gives periods of 577 and 416 ms. [Royon-Lebeaud, Hopfinger and Cartellier](https://doi.org/10.1017/S0022112007004764) give natural periods of 572 and 413 ms. The test covers small waves in straight cylinders. For a tapered wall the calculation uses the radius at the mean waterline.

Remove the glass and every parcel keeps its position and velocity. As the column falls, open the cube. The percentage pooled tells you how much of the fill has spread into a shallow layer on the table. A drop still in the air contributes nothing to that reading.

The open view follows the spreading water. The camera calculates its distance from the mean squared distance of the parcels from the centre. The same pose gives the same view on the way back.

Water coming down from above presses the pool outwards. The three-dimensional pressure solve removes the part of gravity that the shallow layer already carries. That leaves the impulse from the falling water. The solver adds the slope of the pool and calculates how much the table slows the flow. The [table test](tests/table.mjs) checks both slow flow and the [smooth-bed drag law](https://doi.org/10.1017/jfm.2025.10636) at higher speeds.

[Martin and Moyce](https://www.math.ntu.edu.tw/~shyue/orch08/benchmarks/lowmach/broken-dam/91519.pdf#page=9) filmed water spreading from a cylinder with a radius of 57.15 mm. Their Table 5 gives the time the water reached each mark. The [spill test](tests/spread.mjs) starts with the same radius and two fill heights. It reads the wet edge from the depth field used for the image, in 128 directions.

| Starting height | Distance from centre | Film | Simulation |
| --- | --- | ---: | ---: |
| 57.15 mm | 82.55 to 247.65 mm | 181 ms | 184 ms |
| 114.30 mm | 82.55 to 234.95 mm | 133 ms | 155 ms |

Both rows start at the mark the authors used to synchronize their films. The taller column still takes about 22 ms too long. The experiment used a sector of a cylinder between radial walls. The simulation uses a full cylinder on an open plane. These times describe the motion in the simulation. The browser can take longer to draw it.

The stream and the pool meet on the table. Where they overlap, the light ray passes through one body of water. To find its surface, the renderer [measures how much room the stream occupies above the pool](native/isovolume.h). It takes four vertical lines through each cell, cuts each line at the local water depth and measures the remaining length at different densities. It chooses the density that gives the unpooled water its share of the fill.

The [volume test](tests/volume.mjs) reads the two textures handed to the browser. It integrates the height of the pool and uses sixteen lines per cell to measure the water above it. It checks a pour, two breaks and the collapse of a standing column. This measures the reconstructed field before the glass occludes it. Very small drops can still fall between grid points.

The layer takes its volume from the same parcels as the falling stream. The slope of the layer drives water sideways under gravity. The WebGL renderer follows light through the stream and across the pool, including where they meet. The software renderer keeps its earlier volume model.

Short ripples and broad swells respond differently to the same change in depth. The solver corrects for the smoothing that happens as parcels transfer their volume to the grid and read the pressure back. The correction uses the long-wave expansion of the [finite-depth gravity wave equation](https://ocw.mit.edu/courses/12-802-wave-motion-in-the-ocean-and-the-atmosphere-spring-2008/fca533a5edb5f5d3e975ec4c2e63019f_MIT12_802S08_lec03.pdf). It acts in pairs so the correction itself adds no net sideways force.

The [pressure test](tests/dispersion.c) compares the initial restoring force with that equation for 800 small disturbances. It isolates gravity from contact, surface tension and viscosity. The [layer test](tests/film.c) checks volume, centre of mass and the balance of horizontal forces. The [rewind test](tests/film.mjs) removes the glass, lets the water spread and then runs 246 steps backward and forward. It checks that the height of the water, the light on the table and the heat carried by each parcel all return to the same values.

During a drop the glass and water share a clock. A sideways slosh can turn the falling glass. The mass, balance point and resistance to rotation come from the hollow wall and solid base. On contact, the speed at the lowest point and the thickness of the glass decide whether it bounces or breaks.

Lift the glass and let it fall. Run the break backward, then let it play again. Each line opens in the same place. Reload the page and the next glass has a different set of weak spots.

The [flaw field](native/flaws.h) samples the visit’s material words in the coordinates of the original glass. Moving the vessel across the table carries the flaws with it. Each new branch draws on the work available at impact. The cost depends on the area of the cut and the local resistance along it. Two branches can meet along a different diagonal if it costs less work and improves the shape of the narrower piece.

A chip has three different moments of inertia. Its shape determines how it spins when the water pushes on it or a corner catches the table. The [rotation step](native/prism.h) uses a [symmetric composition](https://doi.org/10.1016/0375-9601(90)90092-3) between contacts. The [table solver](native/table.h) keeps track of the impulse at each supporting corner, so another corner can take some of the load. The impulses accumulate over one contact solve as in [Catto’s description of sequential impulses](https://box2d.org/posts/2024/02/solver2d/).

The ray tracer and the contact solver use the same triangular prisms. A point on a surviving wall face maps back to its original position on the glass. That position determines the curvature and fluting used for reflection and refraction. The new cut faces stay flat.

The [tumbling test](tests/tumble.mjs) checks angular momentum, energy, edge lengths and the angle of a freely spinning shard. The [impact test](tests/flaws.mjs) changes both the material and the direction of impact. The [rewind test](tests/density.mjs) discards the stored change at the instant of fracture, reconstructs it from the earlier state and checks the coordinates of the glass, water and projected light.

The opening pattern, fracture threshold, release of strain energy and contact coefficients are model parameters. The mesh holds up to 384 pieces. The solver approximates the rounded lip as a flat termination when it computes the mass. The intact glass rotates in the plane of the drag. Each fragment can rotate in three dimensions.

The first frame resolves contact in the filled glass. The browser then leaves the glass alone until a gesture changes it. After a stir, the water has to stay quiet for twelve consecutive steps before the solver can sleep. A travelling drop, a moving wall or an unfinished replay keeps it awake. Turning the camera can change the view without changing the water.

The cutaway has a closed-form solution. While the glass rests, the next observation evaluates that solution at the current tick. Rewind follows simulated motion and skips the time spent waiting for a touch. Closing the view leaves the clock running. If the browser suspends the page during a pour, the native clock admits the outstanding steps in small groups on return. An explicit machine hold freezes the clock while the camera remains usable. The [clock and channel test](tests/rest.mjs) compares the sampled clock with explicit steps and checks every lane against the two separate collision layers.

At the rounded rim a bead can touch the glass from either side. Contact removes the component of velocity into the glass while preserving tangential motion. An elevated bead resting on glass can settle. A free drop keeps the clock awake. A broken piece must settle at all three corners. The [contact test](tests/contact.mjs) exercises these distinctions and changes direction repeatedly across checkpoints.

Water parcels in the same pressure grid cell reuse the eight node addresses. Each still contributes its own weight and momentum in the same order. The first 48 steps of undo are kept ready during forward play. Each backward step gives the solver time to reconstruct one older transition.

Recent states store the bitwise differences of changed 64-word tiles. The inverse checks the bitmap and the exact payload length before changing any words. Older states come from checkpoints and replay of recorded inputs. Before arrival the clock samples the model's standing wave and rod phases. The cube opens the twelve-vessel computer and reports the drawing buffer size and measured frame rate.

## Instrument

| Key | Control |
| --- | --- |
| `V` | show or hide the twelve-vessel computer |
| `C` | container form: tumbler, goblet, bowl, flask, open |
| `S` | addressable scale and vessel volume: 1.00e15, 1.00e18, 1.00e21, 1.00e24 |
| `T` | pour, then set upright |
| `R` | run time forward or reverse past t = 0 |
| `Space` | pause |

Drag the glass to lift or tilt it. Release it to drop. Tap the glass control after a break to reset. Drag elsewhere to orbit. Tap to stir the water. Scroll to rewind.

## Publishing

Keep a verified copy of the live `dist` outside the build directory. Run `npm run build` and `npm run verify`. Use `npm run rollout -- /path/to/live/dist /path/to/older/dist --dry-run` to check both stages with Wrangler. The older directory is optional. Set `WRANGLER` to the CLI path if needed.

Remove `--dry-run` to publish. The first stage serves the existing page with both generations of immutable files. The script waits for a full minute of matching reads from the publishing machine before switching the page. It then checks the new page and its dependencies. A failure stops the release at the active stage. Check the live URL before retrying. Use `npm run rollout -- --verify-only` to compare the current build with the public page and hashed assets without deploying.

The browser streams the current module as it arrives. If the first request fails, it checks the alternate copy against the script’s SHA-256 before that copy can run.

On macOS, run `swift scripts/heat-check.swift` to check energy balance and replay in all four vessels. The operating system’s thermal pressure determines how many independent tests can start together. Each test draws its own material words. The browser keeps its native drawing buffer at every pressure level.
