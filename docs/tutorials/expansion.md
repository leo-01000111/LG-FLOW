# A pipe that suddenly widens

Water flows from a pipe of 0.0788 m into one of 0.1524 m. Behind the edge it leaves the wall and turns
back in a long ring-shaped eddy. The flow is turbulent: the Reynolds number is 200 000 on the diameter
and the mean speed of the wide pipe.

This follows the third exercise of a university course on Ansys
([3](https://ccfd.github.io/courses/momp_lab03.html)), which has measurements to compare with. It needs
LG-Flow newer than 0.9.0.

## The case

Open "Pipe expansion" from the list at the top left. The drawing shows half of a cut through the pipe.

| Where | Setting | Value |
|---|---|---|
| Domain | Around an axis | Around y = 0 |
| Fluid | Density, kinematic viscosity | 998.2 kg/m³, 1.004e-6 m²/s |
| Turbulence | Model, at walls | k-epsilon, wall functions |
| axis | Symmetry | |
| inlet | Inlet, profile | `inlet.csv` |
| outlet | Outlet | |
| pipe, step, entry | Wall | |

"Around an axis" turns the 2D drawing into a round pipe, with y as the distance from its centre. The side on
that line has to be of the type Symmetry. The forces are then in newtons, for the whole pipe.

The profile is a table of the speed, k and epsilon across the inlet: the flow at the end of a long
straight pipe, which LG-Flow computed.

## The first run

1. Press Run. It takes about 3000 steps, one or two minutes.
2. In Results, open Section line. Set the direction to Horizontal, "At y" to 0.07271, the plot to
   "Velocity along it" and "Divide by speed" to 5.637, the speed on the axis before the step.
3. The line runs 3.5 mm from the wall. Where the plot is negative, the water flows back.

The exercise links a file with the speeds measured along this line. Set Reference to "From a file"
and choose it. The other two files are for a vertical line at x = 0.0119 m, one for Velocity and one for
Turbulent energy. In the files that place is x = -0.0381 m, because the drawing starts 0.05 m before the
step, and the app counts from its left end.

## Wall functions or thin cells

The cells of this case are 4 mm wide, far too thick to follow the flow down to the wall. Wall functions
bridge the gap with the known speed profile near a smooth wall. They need a y+ between 30 and 300,
which the status bar shows after a run: here it is at most 243.

"Pipe expansion, resolved walls" has a first cell of 0.05 mm at the walls, a y+ of at most 5, and
"Resolved, two layers" as the wall treatment.

| | Length of the eddy | Largest backflow |
|---|---|---|
| Wall functions | 0.355 m | 15 % |
| Resolved walls | 0.338 m | 14 % |
| Measured | 0.331 m | 13 % |

The length is where the flow on the line of the plot turns, and the backflow is relative to the speed on
the axis before the step. Wall functions are less accurate here, because the flow in an
eddy does not have the profile they assume.

## What the inlet does

In the first case, try other inlets. For a constant k and epsilon write a file with two lines of
points, `0 4.93 1 1` and `0.0394 4.93 1 1`, under the names `y speed k epsilon`. For the last row clear
the profile, and set the horizontal speed to 4.93, the intensity to 0.04 and the inlet diameter to 0.0788.

| Inlet | Length of the eddy | Largest backflow |
|---|---|---|
| Profile | 0.355 m | 15 % |
| Constant speed, k = 1 m²/s², epsilon = 1 m²/s³ | 0.245 m | 22 % |
| Constant speed, intensity 4 %, diameter 0.0788 m | 0.344 m | 19 % |
| Measured | 0.331 m | 13 % |

k = 1 m²/s² is ten times what a pipe has. It mixes the water so strongly that the eddy ends too early. An
intensity and a diameter come much closer, even without knowing the profile.

## First or second order

With the velocity on Upwind, under Solve, Accuracy, the same case gives an eddy of 0.255 m and a backflow of
20 %. The first-order error acts like extra viscosity.

## What this leaves out

- k and epsilon always use first-order upwind differences here.
- Just before the step the computed k near the wall is about half of the measured one.
- The measurement has a second, small eddy in the corner behind the step, turning the other way. Wall
  functions do not show it. With resolved walls it is there, but much shorter.
- With first cells of 0.02 mm the residual stops at 1e-3, because the flow at the edge keeps wobbling a little. The
  results stay the same.
