# aquarius water

[![aquarius water](.github/social-preview.jpg)](https://water.aquariuslab.org/)

[pick up the glass](https://water.aquariuslab.org/). tilt it until the water pours over the rim. drop it hard enough and the wall breaks. run the impact backward.

## what runs

the first reading distinguishes two scales. the default rod model has 2,048 lanes, one million parallel channels per lane and 488,281,250,000,000 sites per channel. together they give 10²⁴ addressable hard rods. each channel uses the equal-mass one-dimensional collision law. a discrete difference across sites and channels lets the machine evaluate a sum from its boundary terms. individual addresses remain queryable.

the water has 8,192 moving parcels. each carries an equal share of the fill volume. the solver transfers their velocities to a sparse three-dimensional grid, solves for pressure across the cell faces, then returns the change in velocity to each parcel. close pairs exchange normal impulses. the rod model drives the liquid through the same 2,048 lanes at every scale.

every material address now has a contact in a channel. the four parcels with indices equal modulo 2,048 divide the lane into four equal intervals. the remainder picks a sheet and a site. the probe reads the partner, the packet and the exact impact time in units of 1/2,048 of a half-step. the parcel supplies the moving frame. inside that frame, the x coordinate follows the exact one-dimensional hard-rod flight. the y and z indices select the row. at a row seam the channel continues in the next row’s coordinates. the channel distance is periodic and can differ from the straight-line distance between parcels.

`probeMolecule(id, substep)` observes the two upcoming contact layers in the current parcel frame. valid substeps are 0 through 4096. each half-step takes 2048 of them. at impact the particle keeps its site and takes its partner’s velocity. the contact gives the exact doubled centre `center2`, the material id `partnerMaterial`, and the outgoing velocity `speedAt` at the instant of exchange. a tap and a hold read the same top-face address inside the machine. the native reader preserves its displacement in double precision. light sees the height field after contact and pressure have moved the liquid. rays from both sides use the same surface normal and dielectric reflectance.

each lane has a steering actuator. tapping the water also changes an individual packet at the strongest point of circulation. each displaced packet has its own sheet, lane and origin. two touches in the same lane can change two different collisions. a later displacement of the same packet replaces its previous value. zero removes that displacement. an explicit displacement takes precedence where it coincides with the actuator. each active packet uses 16 bytes, reported as contactBytes separately from the fluid arrays. the visit records the exact XOR for each edit and includes the sparse contacts at block boundaries.

hold still on the water for 380 ms. the liquid pauses at the selected material address. slide horizontally to move that one packet by up to 63 units in either direction. release to apply only that change to the next contact. no splash impulse is applied. rewind and try a different offset at the same instant. cancelling a hold restores the earlier playback state.

tap the glass. water moves down at the centre of the tap and rises around it. the velocity comes from the stream function in [aquarius A4](https://git.colony.technology/pulsar/src/branch/main/paper/lean/aquarius/euler_closure.lean). A4 describes steady flow inside an ellipsoid with a slip boundary. here a smooth cutoff confines that circulation to part of the liquid. the solver measures how much of it is already present and removes it from the numerical smoothing step. pressure and contact still act on the entire flow.

the [closure test](tests/closure.mjs) checks the analytic pressure at five viscosities, including zero. it also follows a material address through a tap, a pour and reversal. each of the 8,192 parcels carries a block of addresses. the subaddresses move with that parcel and share its dynamics.

on first load, Web Crypto supplies one 32-bit word per parcel. [pbit](native/pbit/NOTICE) verifies those 32 KiB in four batches and unwinds each batch. the words choose points on the surface and set the initial velocity variance for each parcel mass at an assumed 293.15 K. reversal uses the same words.

open the cube to see viscous heat in joules. two parcels share the energy they lose to normal viscosity. each parcel also keeps the work it loses to shear as it slides across the table. rewind restores the reading. a fresh fill starts at zero. the meter excludes glass friction, pressure corrections and the heat of the device.

when glass breaks, the fastest parcel sets the time step for the next frame. water and shards move together in two to sixteen steps. after the pressure solve, a second calculation checks for places where the water outside the vessel has crowded together. it uses the [density projection method of Kugelstadt and colleagues](https://www.animation.rwth-aachen.de/publication/0566/) as a starting point. overfilled cells push the surrounding water outward. this correction changes positions and leaves velocities alone.

two equal flows out of opposite faces of a cell average to zero. the solver keeps the difference between them as well. a parcel on the left moves left and one on the right moves right. the [packing test](tests/packing.mjs) checks this case in 512 separate cells, then repeats it with room between the parcels.

the optical pass samples the current wall shape, water and broken glass at the drawing buffer’s full dimensions. during a pour a local covariance matrix lets a sheet stretch along the flow. at both the front and back waterlines the renderer measures how much of each pixel sits above or below the surface before it combines the two colours.

the browser starts fetching the water program as soon as it reads the head of the page. when it reaches the canvas it can already start compiling the two shaders for the first frame. the renderer compares them with the running build before it draws.

a ray that misses the glass and its reflection can go straight to the room. inside the glass, the lowest and highest points of the water bound the search for the surface. the upper bound includes the rise at the wall. the [aperture test](tests/aperture.mjs) checks both shaders and follows those bounds as each glass tips and returns upright in reverse.

a narrow stream can fill a long strip of space. the renderer fits a rectangular window around it and sends the occupied slices to the GPU. if the water spreads farther than a single texture can hold, the renderer divides the same grid into overlapping blocks. the [density test](tests/density.mjs) compares every sample in a window with the corresponding block, checks the shared faces and repeats the sequence in reverse.

a ray crossing the water now gets thirteen rounds of refinement between its dry and wet samples. after the glass breaks, each fragment has a tight box around its six corners. a [surface area heuristic](https://www.pbr-book.org/4ed/Primitives_and_Intersection_Acceleration/Bounding_Volume_Hierarchies) groups these boxes for the rays. the separate collision solver keeps its original order, so turning the camera cannot change the impact.

push the glass sideways and watch the water climb one wall, then the other. for small waves in an upright glass, the solver reads the position and velocity of the water and corrects the pressure response of the lowest sloshing mode. the fill depth and radius set its period. in free fall the correction switches off.

the [cylinder test](tests/slosh.mjs) measures the surface at opposite walls. for radii of 150 and 78 mm, it gives periods of 577 and 416 ms. [royon-Lebeaud, Hopfinger and Cartellier](https://doi.org/10.1017/S0022112007004764) give natural periods of 572 and 413 ms. the test covers small waves in straight cylinders. for a tapered wall the calculation uses the radius at the mean waterline.

remove the glass and every parcel keeps its position and velocity. as the column falls, open the cube. the percentage pooled tells you how much of the fill has spread into a shallow layer on the table. a drop still in the air contributes nothing to that reading.

the open view follows the spreading water. the camera calculates its distance from the mean squared distance of the parcels from the centre. the same pose gives the same view on the way back.

water coming down from above presses the pool outwards. the three-dimensional pressure solve removes the part of gravity that the shallow layer already carries. that leaves the impulse from the falling water. the solver adds the slope of the pool and calculates how much the table slows the flow. the [table test](tests/table.mjs) checks both slow flow and the [smooth-bed drag law](https://doi.org/10.1017/jfm.2025.10636) at higher speeds.

[martin and Moyce](https://www.math.ntu.edu.tw/~shyue/orch08/benchmarks/lowmach/broken-dam/91519.pdf#page=9) filmed water spreading from a cylinder with a radius of 57.15 mm. their Table 5 gives the time the water reached each mark. the [spill test](tests/spread.mjs) starts with the same radius and two fill heights. it reads the wet edge from the depth field used for the image, in 128 directions.

| Starting height | Distance from centre | Film | Simulation |
| --- | --- | ---: | ---: |
| 57.15 mm | 82.55 to 247.65 mm | 181 ms | 184 ms |
| 114.30 mm | 82.55 to 234.95 mm | 133 ms | 155 ms |

both rows start at the mark the authors used to synchronize their films. for the 114.30 mm column, the simulated front reaches the mark 22 ms after the filmed front. the experiment used a sector of a cylinder between radial walls. the simulation uses a full cylinder on an open plane. these times describe the motion in the simulation. the browser can take longer to draw it.

the stream and the pool meet on the table. where they overlap, the light ray passes through one body of water. to find its surface, the renderer [measures how much room the stream occupies above the pool](native/isovolume.h). it takes four vertical lines through each cell, cuts each line at the local water depth and measures the remaining length at different densities. it chooses the density that gives the unpooled water its share of the fill.

the [volume test](tests/volume.mjs) reads the two textures handed to the browser. it integrates the height of the pool and uses sixteen lines per cell to measure the water above it. it checks a pour, two breaks and the collapse of a standing column. this measures the reconstructed field before the glass occludes it. very small drops can still fall between grid points.

the layer takes its volume from the same parcels as the falling stream. the slope of the layer drives water sideways under gravity. the WebGL renderer follows light through the stream and across the pool, including where they meet. the software renderer keeps its earlier volume model.

short ripples and broad swells respond differently to the same change in depth. the solver corrects for the smoothing that happens as parcels transfer their volume to the grid and read the pressure back. the correction uses the long-wave expansion of the [finite-depth gravity wave equation](https://ocw.mit.edu/courses/12-802-wave-motion-in-the-ocean-and-the-atmosphere-spring-2008/fca533a5edb5f5d3e975ec4c2e63019f_MIT12_802S08_lec03.pdf). it acts in pairs so the correction itself adds no net sideways force.

the [pressure test](tests/dispersion.c) compares the initial restoring force with that equation for 800 small disturbances. it isolates gravity from contact, surface tension and viscosity. the [layer test](tests/film.c) checks volume, centre of mass and the balance of horizontal forces. the [rewind test](tests/film.mjs) removes the glass, lets the water spread and then runs 246 steps backward and forward. it checks that the height of the water, the light on the table and the heat carried by each parcel all return to the same values.

during a drop the glass and water share a clock. a sideways slosh can turn the falling glass. the mass, balance point and resistance to rotation come from the hollow wall and solid base. on contact, the speed at the lowest point and the thickness of the glass decide whether it bounces or breaks.

lift the glass and let it fall. run the break backward, then let it play again. each line opens in the same place. reload the page and the next glass has a different set of weak spots.

the [flaw field](native/flaws.h) samples the visit’s material words in the coordinates of the original glass. moving the vessel across the table carries the flaws with it. each new branch draws on the work available at impact. the cost depends on the area of the cut and the local resistance along it. two branches can meet along a different diagonal if it costs less work and improves the shape of the narrower piece.

a chip has three different moments of inertia. its shape determines how it spins when the water pushes on it or a corner catches the table. the [rotation step](native/prism.h) uses a [symmetric composition](https://doi.org/10.1016/0375-9601(90)90092-3) between contacts. the [table solver](native/table.h) keeps track of the impulse at each supporting corner, so another corner can take some of the load. the impulses accumulate over one contact solve as in [Catto’s description of sequential impulses](https://box2d.org/posts/2024/02/solver2d/).

the ray tracer and the contact solver use the same triangular prisms. a point on a surviving wall face maps back to its original position on the glass. that position determines the curvature and fluting used for reflection and refraction. the new cut faces stay flat.

the [tumbling test](tests/tumble.mjs) checks angular momentum, energy, edge lengths and the angle of a freely spinning shard. the [impact test](tests/flaws.mjs) changes both the material and the direction of impact. the [rewind test](tests/density.mjs) discards the stored change at the instant of fracture, reconstructs it from the earlier state and checks the coordinates of the glass, water and projected light.

the opening pattern, fracture threshold, release of strain energy and contact coefficients are model parameters. the mesh holds up to 384 pieces. the solver approximates the rounded lip as a flat termination when it computes the mass. the intact glass rotates in the plane of the drag. each fragment can rotate in three dimensions.

the first frame resolves contact in the filled glass. the browser then leaves the glass alone until a gesture changes it. after a stir, the water has to stay quiet for twelve consecutive steps before the solver can sleep. a travelling drop, a moving wall or an unfinished replay keeps it awake. turning the camera can change the view without changing the water.

the cutaway has a closed-form solution. while the glass rests, the next observation evaluates that solution at the current tick. rewind follows simulated motion and skips the time spent waiting for a touch. closing the view leaves the clock running. if the browser suspends the page during a pour, the native clock admits the outstanding steps in small groups on return. an explicit machine hold freezes the clock while the camera remains usable. the [clock and channel test](tests/rest.mjs) compares the sampled clock with explicit steps and checks every lane against the two separate collision layers.

at the rounded rim a bead can touch the glass from either side. contact removes the component of velocity into the glass while preserving tangential motion. an elevated bead resting on glass can settle. a free drop keeps the clock awake. a broken piece must settle at all three corners. the [contact test](tests/contact.mjs) exercises these distinctions and changes direction repeatedly across checkpoints.

water parcels in the same pressure grid cell reuse the eight node addresses. each still contributes its own weight and momentum in the same order. the first 48 steps of undo are kept ready during forward play. each backward step gives the solver time to reconstruct one older transition.

recent states store the bitwise differences of changed 64-word tiles. the inverse checks the bitmap and the exact payload length before changing any words. older states come from checkpoints and replay of recorded inputs. before arrival the clock samples the model's standing wave and rod phases. the cube opens the twelve-vessel computer and reports the drawing buffer size and measured frame rate.

## instrument

| Key | Control |
| --- | --- |
| `V` | show or hide the twelve-vessel computer |
| `C` | container form: tumbler, goblet, bowl, flask, open |
| `S` | addressable scale and vessel volume: 1.00e15, 1.00e18, 1.00e21, 1.00e24 |
| `T` | pour, then set upright |
| `R` | run time forward or reverse past t = 0 |
| `Space` | pause |

drag the glass to lift or tilt it. release it to drop. tap the glass control after a break to reset. drag elsewhere to orbit. tap to stir the water. scroll to rewind.

## publishing

keep a verified copy of the live `dist` outside the build directory. run `npm run build` and `npm run verify`. use `npm run rollout -- /path/to/live/dist /path/to/older/dist --dry-run` to check both stages with Wrangler. the older directory is optional. set `WRANGLER` to the CLI path if needed.

remove `--dry-run` to publish. the first stage serves the existing page with both generations of immutable files. the script waits for a full minute of matching reads from the publishing machine before switching the page. it then checks the new page and its dependencies. a failure stops the release at the active stage. check the live URL before retrying. use `npm run rollout -- --verify-only` to compare the current build with the public page and hashed assets without deploying.

the browser streams the current module as it arrives. if the first request fails, it checks the alternate copy against the script’s SHA-256 before that copy can run.

on macOS, run `swift scripts/heat-check.swift` to check energy balance and replay in all four vessels. the operating system’s thermal pressure determines how many independent tests can start together. each test draws its own material words. the browser keeps its native drawing buffer at every pressure level.
