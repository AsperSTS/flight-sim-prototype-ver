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

Duelo 1 contra 1 por UDP en red local. Uno crea la sala y el otro se une; no
hay servidor dedicado:

1. **MENÚ → MULTIJUGADOR**. La primera vez aparece un aviso de permiso de red:
   el juego abre un puerto UDP mientras esa pantalla o la partida estén
   abiertas, y lo cierra al volver al menú o cerrar el juego.
2. **CREAR SALA** en el equipo anfitrión. Aparece su IP local y el puerto
   (45871 por defecto). Si el sistema pregunta, permite la red privada.
3. En el otro equipo, la lista **SESIONES EN LA RED** se llena sola con las
   salas del segmento: un clic se une. Si el escaneo no la encuentra, se
   puede escribir la IP en **UNIRSE**.
4. Cuando los dos digan **CONECTADO**, **DESPEGAR**.

El escaneo manda un sondeo por broadcast al puerto elegido y cada anfitrión
contesta con su nombre y si está libre o en partida. No usa ningún servicio
externo y no deja nada abierto al salir.

Cada piloto simula su avión con la física completa y manda su estado 30 veces
por segundo; el otro lo dibuja interpolado. Los impactos los decide quien
dispara y viajan como evento, así que el casco que manda es siempre el del
aviador que lo recibe. Se reaparece a los 5 segundos: el duelo no termina al
primer derribo.

Si el router o el firewall bloquea el puerto, hay que permitir UDP en la red
privada para la aplicación. En la misma WiFi no hace falta tocar nada más.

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
