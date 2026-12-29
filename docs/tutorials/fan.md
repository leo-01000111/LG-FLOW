# A radial fan

A wheel with 11 straight blades turns in a housing. The air comes in through the middle and leaves
through an opening on the right. The question is how much air the fan moves, and how hard the wheel
is to turn.

This follows the sixth exercise of a university course on Ansys
([momp_lab06](https://ccfd.github.io/courses/momp_lab06.html)). It needs LG-Flow newer than 0.9.0.

If you only want the result, open "Radial fan" from the list at the top left and go to
[The run](#the-run).

## The case

| Where | Setting | Value |
|---|---|---|
| Blades | From and to, thickness | 0.1 m and 0.2 m from the axis, 0.01 m |
| Inlet | Circle around the axis | 0.14 m across |
| Housing | Radii of the three arcs | 0.35 m, 0.33 m and 0.25 m |
| Outlet | Height | 0.23 m |
| Fluid | Air | 1.2 kg/m³, 1.51e-5 m²/s |
| Rotor | Speed | 300 rad/s |

## The new case

1. Press Ctrl+N. Give it a name, choose Draw it, and make it about 0.7 by 0.7 m.
2. Choose Air and Turbulent, then Create. The sketch editor opens with an empty sketch.

The origin is the axis of the fan. The wheel of the mouse zooms. Escape ends a tool, and Ctrl+Z takes
back a step.

## The inlet and one blade

1. Press C for a circle and click the origin. Type 0.14 and press Enter.
2. Press S to select, click the circle, and type inlet as its side in the panel on the left. Zoom
   out until there is room for the housing.
3. Press L and draw a line from the origin straight up to about y = 0.3. Select it and click
   Construction. It only helps to draw, and the flow does not see it.
4. Press R and draw a rectangle over that line, from (-0.05, 0.1) to (0.05, 0.2).
5. Select its two lower corners and then the construction line, holding Shift, and click Symmetric.
6. Select all four sides of the rectangle, holding Shift, and type blade as their side.
7. Press D for sizes. Click what is to be measured, then the place for the text, and type:
   - the origin and the lower side of the blade: `blade_in = 0.1`
   - the right side of the blade: `blade_length = 0.1`
   - the upper side of the blade: `thickness = 0.01`

## The housing

Draw it roughly first. The sizes put it right afterwards.

1. Press L and click (0.2, -0.15), (0.3, -0.15), (0.3, -0.4) and (-0.05, -0.4). Press Escape.
2. Press A for arcs. Each takes three clicks: where it begins, where it ends, and a place on it.
   Move the third one until the word "tangent" appears at the cursor.

   | Arc | From | To | By way of |
   |---|---|---|---|
   | Left | (-0.05, -0.4) | (-0.05, 0.35) | the far left |
   | Top right | (-0.05, 0.35) | (0.3, 0) | the upper right |
   | Bottom right | (0.3, 0) | (0.2, -0.15) | the lower right |

3. Press D, click each arc and a place next to it, and type its radius: 0.35 for the left one, 0.33
   for the top right and 0.25 for the bottom right.
4. Press S. Select the centres of the two arcs on the right and click Horizontal. Select the centres
   of the top right and the left arc and click Vertical. Select the centre of the top right arc and
   the origin and click Horizontal.
5. Press D again for the last three sizes:
   - that same centre and the origin: `offset = 0.05`
   - the vertical line on the right: `outlet = 0.23`
   - the origin and the lower right corner, with the text below them: `reach = 0.25`
6. Select the vertical line on the right and type outlet as its side.

## Eleven blades

1. Select one side of the blade and the origin, and click Copies around. Type 11.
2. In the list of sides, rename wall to housing.
3. The panel says that the sketch is closed and can still move in one way, which is the length of the
   construction line. Click Save sketch.

The names of the sizes can be used in other sizes. With `2 * blade_in` as `blade_length`, for example,
the blades grow with the inner radius of the wheel.

## The settings

1. In Physics, open Rotor. Set the speed to 300 rad/s, the radius to 0.21 m and the cell size to
   0.01 m. Click "1 more" and set the inner radius to 0.09 m. Everything between the two radii turns,
   so the circles have to pass between the blades and what stands still. The picture shows them.
2. Set the inlet to Pressure inlet with 0 Pa, and the housing and the blade to Wall. The outlet is
   already an outlet with 0 Pa. With the same pressure on both sides, only the wheel moves the air.
3. In Geometry, open Mesh. Set the size of the cells to 0.018 m and the first one at walls to 4e-6 m.
4. Click Make the mesh to see it before the run. It has about 23,800 cells. Show > Worst cells marks
   the ones with the sharpest corners.
5. In Solve, open Relaxation and set 0.5 for the velocity and 0.2 for the pressure. With the usual
   values the run is less steady.

## The run

Press Run. It takes a minute or two and stops after 2000 steps. The residual levels off near 2e-3
and does not reach its limit, because the wakes of the blades keep moving a little. What counts
is that flow rate and torque have settled, which takes about 1600 steps.

The Forces tab has both. The row of the inlet gives the flow, and that of the rotor the torque of the
air on the wheel. It is negative, because the air holds the wheel back. Everything is per metre of
depth, since the case is 2D.

| | Flow in | Torque | Power |
|---|---|---|---|
| 300 rad/s | 12.5 m²/s | -187 N | 56 kW/m |
| 300 rad/s, another mesh | 12.1 m²/s | -180 N | 54 kW/m |
| 300 rad/s, cells of 5 mm along the blades | 12.6 m²/s | -189 N | 57 kW/m |
| 150 rad/s | 6.1 m²/s | -46 N | 6.8 kW/m |

The power is the torque times the speed. Making the mesh again can change a few cells, and that is
enough to move the result between the first two rows. A difference of less than 4 % between two
designs therefore says nothing. The finer cells of the third row are set in Geometry, under Mesh, Along
sides.

Half the speed gives half the flow, a quarter of the torque and an eighth of the power, as the fan
laws say. To try it, change the speed and run again. The Runs tab keeps both runs.

## What this leaves out

- The wheel stands still in the mesh, and the flow is computed for this one position of the blades (a
  frozen rotor). A real fan sees all positions, one after the other.
- A 2D fan has no side walls and no turn from the axis into the wheel, so a real one moves less air.
- There is no measurement of this fan to compare with. The wheel alone was checked: the flow lags
  behind the blades by as much as the formulas of Stanitz and Wiesner say, with a slip factor of 0.81
  against 0.82 and 0.81.
