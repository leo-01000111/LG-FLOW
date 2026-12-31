# Air through a nozzle

Air flows through a round nozzle that narrows from a radius of 10 cm to 8 cm and widens again. With enough
pressure it passes the speed of sound in the narrowest part, the throat, and then no more air fits
through, however low the pressure behind it gets. With more pressure in front there is a shock.

This follows the fifth exercise of a university course on Ansys
([5](https://ccfd.github.io/courses/momp_lab05.html)). It needs LG-Flow 0.11.0 or later;
the parts on second order and on time need 0.12.0.

## The case

Open "Nozzle" from the list at the top left. The drawing is half of a cut through the nozzle.

| Where | Setting | Value |
|---|---|---|
| Domain | Around an axis | Around y = 0 |
| Fluid | Density is | That of a gas |
| Fluid | Gas constant, ratio of heats | 287.05 J/(kg·K), 1.4 (air) |
| Turbulence | Model | k-omega SST |
| Mesh | Size, first at walls | 0.004 m, 4e-6 m |
| inlet | Pressure inlet | 91192.5 Pa (0.9 atm), 300 K |
| outlet | Outlet | 74666.4 Pa |
| axis | Symmetry | |
| wall | Wall | |

Pressures are absolute in compressible flow, so the air in the room has 101325 Pa and not 0. Those at the
inlet, and the temperature, belong to the air at rest before it starts to move.

## The first run

1. Press Run. It takes about 450 steps, less than a minute.
2. Choose Mach number in the list above the picture. The Mach number is the speed over that of sound.
   At the wall in the throat it reaches about 1.1, on the axis it stays just below 1.
3. Open Forces at the bottom. The last rows have the mass flow, 4.23 kg/s in and out.

Without friction, a throat of this size at the speed of sound lets 4.28 kg/s through (0.0404 times the
area, the pressure and one over the root of the temperature). The computed value is 1 % lower, since the
slow air at the wall takes some room.

The status bar shows y+, which is about 1. The model needs that, because it follows the flow
down to the wall. It is why the first cell is so thin.

## With a shock

Set the pressure of the inlet to 111457.5 Pa (1.1 atm) and run again.

Behind the throat the air now keeps getting faster, up to about Mach 1.46. Then it drops below the speed of
sound within a few cells: that is the shock. The pressure rises there so suddenly that the air at the
wall cannot follow, and leaves it.

To see the jump, open Section line, set the direction to Horizontal, "At y" to 0.01 and the plot to
Mach number. For Mach 1.45 theory gives 0.72 behind a shock, and the plot falls to 0.73.

The mass flow is 5.17 kg/s. It grew by the same factor as the pressure, 1.22, although the pressure at the
outlet stayed the same. The flow is choked: only the state in front of the throat counts.

## A mesh that refines itself

The shock is as wide as the cells it lies in. Small cells everywhere would be slow, and where the shock will
be is not known before the run.

1. Under Geometry, Mesh, set "Refine by itself" to "On".
2. Run again, and switch on the mesh in the list next to that of the fields.

Every 100 steps the cells with a large change of pressure are split, and those where it is small are joined
again. After ten times the mesh has 19 000 cells instead of 8 300, most of the new ones at the shock and
at the throat. Cells in the thin layer at the wall are only halved along it.

"Split above" and "Join below" set how eager it is. The numbers are relative to the mean change over the
domain. Smaller ones give more cells.

## First or second order

The case uses first-order differences ("Upwind", under Solve), like the exercise. They smear the flow a
little, and settle fast. For second order choose Linear upwind and set the Courant number to 30. That takes
1300 steps at 0.9 atm and 2600 at 1.1 atm.

| | Largest Mach number | Mass flow |
|---|---|---|
| 0.9 atm, first order | 1.13 | 4.23 kg/s |
| 0.9 atm, second order | 1.09 | 4.25 kg/s |
| 1.1 atm, first order | 1.46 | 5.17 kg/s |
| 1.1 atm, first order, refined mesh | 1.45 | 5.18 kg/s |
| 1.1 atm, second order | 1.31 | 5.20 kg/s |

At 1.1 atm the order matters. With second order the air leaves the wall earlier, and the shock stands on the axis at
x = 0.248 m instead of 0.280 m, so the air gets less fast in front of it. Meshes from 3.5 to 6 mm agree on that
within 1 mm. A finer mesh does not correct first order here: the refined one still has the shock at 0.275 m.

One run does not settle: 1 atm at the inlet, where the shock keeps moving to and fro just behind the throat. On a mesh
that refines itself, second order with a shock may flicker by a few tenths of a percent, depending on the cell size.
In 0.12.0 and older it never settles.

## In time

A steady run looks for a flow that does not change. It cannot tell whether the air would stay in it. For that, set
under Solve, Time:

| Setting | Value |
|---|---|
| Run | Time-accurate |
| Time step | 2e-5 s |
| Courant number | 30 |

Use Linear upwind and 6 mm cells, and 1500 steps for 30 ms. This takes several minutes. In `case.cfg` you can add
`solver.steady_start = 5000`, and the run begins with the steady flow.

The outlet matters here. As in a steady run it holds its pressure, and sound that reaches it is sent back into the
nozzle. Once the run is time-accurate, the outlet also has the setting Sound. With "Leaves" the sound goes out, and only
the mean pressure is held. This is how much the mass flow at the outlet ends up swinging (rms):

| Inlet | Sound is reflected | Sound leaves |
|---|---|---|
| 1.1 atm | 12 %, about 200 times a second | stays in the steady flow, 5.20 kg/s |
| 1 atm | 8 %, about 180 times a second | 2 % around 4.73 kg/s, between 300 and 400 times a second |

At 1.1 atm the echo from the outlet drives the swinging. Small disturbances grow over about 20 ms, and they grow the
same with half the time step and on a mesh of 4.5 mm. Without the echo they die away. At 1 atm the shock moves in either case,
which is why that steady run never settles. At 0.9 atm, where there is no shock, the flow hardly moves.

With first order the flow at 1.1 atm stays still even with the echo, because the smearing damps the disturbances.

Which outlet is right depends on what follows the nozzle. In front of a large room the pressure is held and much of
the sound returns, in a long pipe it leaves. Without a measurement of this nozzle the numbers are an estimate.

## What this leaves out

- There is no measurement of this nozzle to compare with. A shock in a slender nozzle without friction
  stands within 1 % of the length from where one-dimensional theory puts it (`NozzleShock` in the README).
- The energy of the turbulence is not counted in the pressure.
- It is a flow around an axis, so the shock cannot tilt or turn.
