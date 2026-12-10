# Су-57 · Simulador de dinámica de vuelo

Videojuego de simulación aérea con fines educativos. La idea es **entender la
física de la aeronáutica** jugando: nada de aquí es material operativo, todo
son modelos simplificados y de ficción.

Integra las ecuaciones de Newton-Euler en 6 grados de libertad a 240 Hz con
Runge-Kutta de cuarto orden, y las pruebas verifican el viraje y la
conservación de energía contra las identidades analíticas exactas: el
simulador no conoce esas fórmulas, emergen de integrar la física.

Las seis fuerzas se dibujan como flechas 3D junto al avión, el ángulo de
ataque se ve a escala y el velo por G se vive en primera persona. En
[`docs/`](docs/README.md) hay un curso de 17 volúmenes de acompañamiento.

```bash
./compilar.sh volar
```

Requiere `cmake`, `glm` y `eigen` (`brew install cmake glm eigen`); raylib
viene incluido en `raylib/thirdparty/`.

| Orden | Qué hace |
|-------|----------|
| `./compilar.sh` | compila |
| `./compilar.sh volar` | compila y vuela |
| `./compilar.sh pruebas` | pasa las pruebas de física |
| `./compilar.sh final` | compilación de entrega, con recursos e icono |
| `./compilar.sh limpiar` | borra `build/` y `build-final/` |

La entrega vive en `raylib/build-final/` y se llama `maz-simulator`: el
binario con su carpeta `resources/` al lado y, en macOS, un
`maz-simulator.app` con su `.icns`, para que el Finder y el Dock enseñen el
icono. El icono (`resources/ui/logo*.png`, `logo.ico`, `logo.icns`) es una
marca genérica de aviación de combate, sin texto: lo genera `./tools/logo.py`
y no se toca a mano.

`F1` muestra los controles completos. Esenciales: `W S A D Q E` mandos,
`↑↓` y `Mayús` gas, `G V B` tren, flaps y aerofreno. Para experimentar:
**`F`** desconecta el fly-by-wire y **`X`** alterna el limitador de α.

## Estructura

```
raylib/
  src/
    core/      física genérica: atmósfera, 6DOF, entorno
    vehicles/  el Su-57: aerodinámica, malla
    control/   fly-by-wire y empuje vectorial
    combat/    armas
    view/      render, HUD, terreno · no toca la física
    app/       ventana y bucle
  tests/       pruebas de física
docs/          el curso
```

La física no sabe que existe una ventana (`app → view → core`): por eso las
pruebas pueden enlazarla sola.

## Honestidad sobre los datos

Estructura correcta, datos aproximados. Newton-Euler y la atmósfera ISA son
exactas; los coeficientes del Su-57 son estimaciones razonadas, porque los
datos reales no son públicos. Mecanismos reales; números plausibles.
