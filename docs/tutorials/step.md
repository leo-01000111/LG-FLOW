# Water over a step

Water flows through a channel that suddenly gets deeper. Behind the step it turns back along the
floor, and further on it comes back to the floor. The question is how far behind the step.

This follows the first two exercises of a university course on Ansys
([1](https://ccfd.github.io/courses/momp_lab01_EN.html),
[2](https://ccfd.github.io/courses/momp_lab02_EN.html)). It needs LG-Flow newer than 0.9.0.

## The case

Open "Water over a step" from the list at the top left.

| Where | Setting | Value |
|---|---|---|
| Domain | Size | 0.7 m by 0.03 m |
| Shape | Rectangle | 0.22 m by 0.01 m, centre at x = 0.11 m, y = 0.005 m |
| Fluid | Density, kinematic viscosity | 1000 kg/m³, 1e-6 m²/s |
| Left inlet | Parabolic inlet, mean speed | 0.023 m/s |
| Right outlet | Outlet | |
| Top wall, Floor | Wall | |

The rectangle fills the lower left corner, which makes it a step. The Reynolds number on the step
height is 0.023 x 0.01 / 1e-6 = 230.

## The first run

1. In Geometry, open Mesh and set the cells to 233 across and 10 up. They are now 3 mm large.
2. In Solve, open Accuracy and set the velocity to Upwind, which is first order.
3. Press Run. It takes a few seconds.
4. Turn the wheel over the flow to zoom in behind the step, and drag to move the view. A
   double-click shows the whole channel again.

## Where the flow comes back

1. In Results, open Section line. Set the direction to Horizontal, "At y" to 0 and the plot to Wall
   friction.
2. The plot shows the friction on the top of the step, then on the floor. It is negative where the
   water near the floor flows backwards.
3. The line above the plot names the places where the friction is zero. The last one is where the
   flow comes back. Subtract 0.22 m to get the distance from the step.

## Better cells, better scheme

Repeat the run with the velocity on Linear upwind, which is second order, and with 466 x 20 and
932 x 40 cells. The finest mesh takes about a minute. The Runs tab keeps every run, and ticking one
draws its curve over the current one.

| Cells | Upwind | Linear upwind |
|---|---|---|
| 233 x 10 | 5.7 step heights | 8.1 |
| 466 x 20 | 9.2 | 11.2 |
| 932 x 40 | 10.7 | 11.8 |

The second-order results settle at about 12. The first-order ones are still far from it, and the
coarsest mesh is wrong with either scheme.

## Comparing with measurements

The second exercise links files with measured speeds at the step and 6 cm behind it. To compare:

1. Set the section to Vertical at x = 0.28 m and the plot to Velocity.
2. Set Reference to "From a file" and choose the file. The measured points appear on the plot, with
   the RMS difference above it.

In the experiment the flow comes back after 9.8 step heights, not 12. A coarse mesh with a
second-order scheme comes closer to that by accident, because its error happens to have the right
sign. The solver itself agrees with a published solution of a similar step to within 1 %, see
"Step in a channel" in the README. The reason for the difference from the experiment is not known.
