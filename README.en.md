# Su-57 · Flight dynamics simulator

An educational flight-sim video game about **understanding the physics of
aeronautics**. Everything here is a simplified, fictional model: no
operational material, just a teaching toy you can fly.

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

On Windows use PowerShell, with Visual Studio 2022 (Build Tools is enough,
including the C++ desktop workload) and CMake:

```powershell
.\compilar.ps1 volar
```

GLM and Eigen are looked up in vcpkg; if missing, CMake fetches them with
FetchContent, which needs `git` on the PATH.

| Command | What it does |
|---------|--------------|
| `./compilar.sh` | compile |
| `./compilar.sh volar` | compile and fly (`volar` = fly) |
| `./compilar.sh pruebas` | run the physics, sound and network tests (`pruebas` = tests) |
| `./compilar.sh final` | release build, with resources and icon (`final` = release) |
| `./compilar.sh limpiar` | delete `build/` and `build-final/` (`limpiar` = clean) |

On Windows, `.\compilar.ps1` takes the same commands (`compilar`, `volar`,
`pruebas`, `sonidos`, `final`, `limpiar`).

## Multiplayer

A 1v1 duel over UDP on a local network. One machine hosts, the other joins;
there is no dedicated server:

1. **MENU → MULTIPLAYER**. The first time, a network permission notice
   explains that the game opens a UDP port while that screen or the match is
   open, and closes it when returning to the menu or quitting.
2. **CREATE ROOM** on the hosting machine. It shows its local IP and the port
   (45871 by default). Allow private networks if the system asks.
3. On the other machine, **SESSIONS ON THE NETWORK** fills itself with the
   rooms on the segment: one click joins. If the scan misses it, type the IP
   under **JOIN**.
4. Once both say **CONNECTED**, **TAKE OFF**.

Scanning broadcasts a probe to the chosen port; every host answers with its
name and whether it is free or in a match. No external service involved, and
nothing stays open after quitting.

Each pilot simulates their own aircraft with the full physics and sends its
state 30 times per second; the other side draws it interpolated. Hits are
decided by whoever fires and travel as events, so the hull that counts is
always the receiver's. You respawn after 5 seconds: the duel does not end on
the first kill.

If the router or firewall blocks the port, allow UDP on the private network
for the application. On the same WiFi nothing else is needed.

The release build lands in `raylib/build-final/` and is called
`maz-simulator`: the binary with its `resources/` folder alongside and, on
macOS, a `maz-simulator.app` carrying its `.icns` so Finder and the Dock show
the icon. The icon (`resources/ui/logo*.png`, `logo.ico`, `logo.icns`) is a
generic combat-aviation mark with no text: `./tools/logo.py` generates it and
it is never edited by hand.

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
