# A delta wing with a fan

Half of a delta wing stands in a wind tunnel, turned 30 degrees nose up. A fan sits across its middle. Both
are surfaces without thickness: air cannot pass the wing, and the fan raises the pressure of the air
that goes through it. The wind blows at 10 m/s.

This follows the fourth exercise of a university course on Ansys
([4](https://ccfd.github.io/courses/momp_lab04.html)). It needs LG-Flow 0.10.0 or later, with the mesh
generator Gmsh.

## The case

Open "Delta wing with a fan" from the list at the top left.

| Where | Setting | Value |
|---|---|---|
| Domain | Width, height, depth | 6, 2 and 1.5 m |
| Mesh | Cells | 30 by 10 by 8 |
| wing | Shape, drawn in | `wing.draw`, x and z |
| wing | Origin, angle about z | (2.5, 0.8, 0), -30° |
| wing | Cell size | 0.015 m |
| fan | Shape, drawn in | `fan.draw`, y and z |
| fan | Origin, angle about z | (2.5, 0.8, 0), -30° |
| fan | Cell size | 0.006 m |
| Turbulence | Model | Spalart-Allmaras |
| Left side | Inlet | 10 m/s |
| Right side | Outlet | |
| Back side | Symmetry | |
| fan, under Boundaries | Fan, pressure rise | 200 Pa |
| The others | Wall | |

Only half of the wing is there. The back side of the box, z = 0, is the symmetry plane and holds the root of the wing.

## How the surfaces are placed

A surface starts as a flat drawing. `wing.draw` is the wing seen from above, and its origin is the
point where the fan cuts through it. `fan.draw` is half a disc seen from the front.

1. In Geometry, open "Thin surface" and choose the file. The surface appears in the box, and the
   list gets another empty "Thin surface".
2. "Drawn in" says which directions of the box the two axes of the drawing take. The first axis of the wing
   runs along x and the second along z.
3. The origin and the angles then put it in its place. A negative angle about z turns the nose up.
4. Give it a name. In Physics it has its own entry under that name, where it is a wall or a fan.

Surfaces may cross each other and touch the sides of the box. The mesh follows the lines where they meet.

## The mesh

The cells are 0.2 m in the open tunnel, much too large near the wing. Cell sizes on the wing and
the fan refine it there, and a sphere of 0.5 m radius around them holds cells of 0.035 m. The sphere is under
Mesh, as the first region with finer cells. This makes 78 976 cells. The course uses 0.010 m on the
wing and 0.030 m in the sphere, which takes longer to run.

## The run

Press Run. It converges after about 700 steps, in 5 to 10 minutes. Then set the pressure rise of the fan to 0
and run it again. Without a pressure rise the air passes the fan as if it were not there.

| | Fan off | Fan on |
|---|---|---|
| Lift of half the wing | 5.30 N | 5.37 N |
| Drag of half the wing | 3.07 N | 3.10 N |
| Flow through half the fan | 0.0098 m³/s | 0.0154 m³/s |
| Mean speed through the fan | 10.0 m/s | 15.9 m/s |

The numbers are in the Forces tab in Results. The speed is the flow over the area, 9.74 cm². For a disc
alone in this wind the momentum balance gives 15.4 m/s: the mean of the 10 m/s in front of it and the
20.7 m/s far behind it. The wing around the fan changes that a little.

The fan pushes the air with 200 Pa over its area, 0.19 N for this half. That force acts on the fan and is not
part of the forces on the wing. The wing itself gains 1 % of lift.

In the picture, pick Pressure for the colours and z as the slice direction, close to z = 0. The pressure jumps at
the fan. The low pressure on top of the wing lies under the vortex that rolls up along its front edge.

## A fan with a curve

A real fan does not give the same pressure at every flow. In Physics, open the fan and choose
`fan_curve.csv` as its fan curve. The file lists the pressure rise at five flows, from 300 Pa when nothing
gets through to 0 Pa at 0.024 m³/s. The numbers are made up, and count for half the fan, like the case.

Run again. The fan settles at 0.0153 m³/s and 194 Pa, which is a point on the curve. The Forces tab
shows both.

## Thin cells at the walls

In releases after 0.11.0, "First at walls" under Mesh works here too. With 0.04 mm there are thin cells on both sides of
the wing and on the walls of the tunnel. That makes 174 351 cells and a y+ of at most 1.9.
With the fan on, half the wing then lifts 5.26 N with a drag of 3.12 N, 2 % less lift than without thin cells. The run
takes about twice as long.

## What this leaves out

- Without thin cells the y+ at the walls is up to 230, as in the exercise. The friction is
  therefore rough. Most of the force here is pressure, and the flow leaves the wing at its sharp edges.
- The exercise has no measurements. The [validation](../../README.md#thin-walls-and-fans-3d) uses a slender delta wing at 20 degrees
  and a fan alone instead.
- The fan adds no swirl.
