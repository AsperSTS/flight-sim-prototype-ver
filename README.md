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

En Windows se usa PowerShell, con Visual Studio 2022 (Build Tools basta, con
la carga de trabajo de escritorio C++) y CMake:

```powershell
.\compilar.ps1 volar
```

GLM y Eigen se buscan en vcpkg; si no están, CMake los descarga con
FetchContent y para eso hace falta `git` en el PATH.

| Orden | Qué hace |
|-------|----------|
| `./compilar.sh` | compila |
| `./compilar.sh volar` | compila y vuela |
| `./compilar.sh pruebas` | pasa las pruebas de física, sonido y red |
| `./compilar.sh final` | compilación de entrega, con recursos e icono |
| `./compilar.sh limpiar` | borra `build/` y `build-final/` |

En Windows, `.\compilar.ps1` acepta las mismas órdenes (`compilar`, `volar`,
`pruebas`, `sonidos`, `final`, `limpiar`).

## Multijugador

Duelo 1 contra 1 por UDP en red local. Uno crea la sala y el otro se une con
la IP del primero; no hay servidor dedicado:

1. **MENÚ → MULTIJUGADOR → CREAR SALA** en el equipo que hará de anfitrión.
   Aparece su IP local y el puerto (45871 por defecto).
2. En el otro equipo, **UNIRSE**, se escribe esa IP y el mismo puerto.
3. Cuando los dos digan **CONECTADO**, **DESPEGAR**.

Cada piloto simula su avión con la física completa y manda su estado 30 veces
por segundo; el otro lo dibuja interpolado. Los impactos los decide quien
dispara y viajan como evento, así que el casco que manda es siempre el del
aviador que lo recibe. Se reaparece a los 5 segundos: el duelo no termina al
primer derribo.

Si el router o el firewall de Windows bloquea el puerto, hay que abrirlo para
UDP en la red privada. En la misma WiFi no hace falta tocar nada más.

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
