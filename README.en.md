# Su-57 · Flight dynamics simulator

A simulator for **understanding the physics of aeronautics**, not for playing.
It integrates the Newton-Euler equations over 6 degrees of freedom at 240 Hz
with fourth-order Runge-Kutta, and the tests check the turn and energy
conservation against the exact analytical identities: the simulator does not
know those formulas; they emerge from integrating the physics.

The six forces are drawn as 3D arrows beside the plane, the angle of attack
is visible to scale and G-induced greying-out is felt in first person. The
course in [`docs/`](docs/README.md) has 17 accompanying volumes.

```bash
./compilar.sh volar
```

Requires `cmake`, `glm` and `eigen` (`brew install cmake glm eigen`); raylib
is included in `raylib/thirdparty/`.

| Command | What it does |
|---------|--------------|
| `./compilar.sh` | compile |
| `./compilar.sh volar` | compile and fly (`volar` = fly) |
| `./compilar.sh pruebas` | run the physics tests (`pruebas` = tests) |
| `./compilar.sh limpiar` | delete `build/` (`limpiar` = clean) |

`F1` shows the full controls. Essentials: `W S A D Q E` surfaces, `↑↓` and
`Shift` throttle, `G V B` gear, flaps and airbrake. To experiment: **`F`**
disconnects the fly-by-wire and **`X`** cycles the α limiter.

## Structure

```
raylib/
  src/
    core/      generic physics: atmosphere, 6DOF, environment
    vehicles/  the Su-57: aerodynamics, mesh
    control/   fly-by-wire and thrust vectoring
    combat/    weapons
    view/      render, HUD, terrain · does not touch the physics
    app/       window and loop
  tests/       physics tests
docs/          the course
```

The physics does not know a window exists (`app → view → core`): that is why
the tests can link it alone.

## Honesty about the data

Correct structure, approximate data. Newton-Euler and the ISA atmosphere are
exact; the Su-57 coefficients are reasoned estimates, because the real data
is not public. Real mechanisms; plausible numbers.
