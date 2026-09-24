# Су-57 · Simulador de dinámica de vuelo

Un simulador de vuelo escrito para **entender la física de la aeronáutica**,
no para jugar. El panel de la izquierda enseña, en números y en tiempo real,
cada fuerza que actúa sobre el avión y de dónde sale.

Está escrito en **C++ con raylib**, con GLM para el álgebra y Eigen para
resolver el tensor de inercia.

```bash
./compilar.sh volar
```

Necesita `cmake`, `glm` y `eigen` (`brew install cmake glm eigen`). raylib
viene incluido en `raylib/thirdparty/`.

| Orden | Qué hace |
|-------|----------|
| `./compilar.sh` | compila |
| `./compilar.sh volar` | compila y vuela |
| `./compilar.sh pruebas` | compila y pasa las pruebas de física |
| `./compilar.sh limpiar` | borra la carpeta de compilación |

---

## Qué hace distinto a este simulador

**La física es real y verificable.** No hay animaciones ni atajos. Se integran
las ecuaciones de Newton-Euler en 6 grados de libertad a 240 Hz con
Runge-Kutta de cuarto orden. Las pruebas comprueban que el resultado coincide
con las identidades analíticas exactas:

```
2. Viraje nivelado y relacion centripeta
  [OK  ] n concuerda con 1/cos(alabeo) (+-20%)   ->  nz=2.01  teorico=2.01
  [OK  ] R concuerda con v^2/(g tan phi) (+-30%) ->  R=6179  teorico=6223

7. Conservacion de energia (motor y aire apagados)
  [OK  ] energia conservada mejor que 0.5%        ->  deriva max=0.0861 %
```

El simulador no conoce esas fórmulas. Emergen de integrar la física.

**Todo lo invisible se hace visible.** Las seis fuerzas se dibujan como
flechas 3D alrededor del avión, con los mismos colores que en el panel. La
separación entre la cruz del morro y el círculo de la trayectoria **es** el
ángulo de ataque, a escala. La pérdida de visión por G se dibuja como la vive
el piloto: primero se emborrona, luego se vela de gris y al final se cierra.

**Hay un curso completo detrás.** [`docs/`](docs/README.md) contiene 17
volúmenes que explican desde qué es un producto vectorial hasta por qué un
avión no puede volar a Mach 3 aunque le sobre empuje.

---

## Lo que se modela

| Área | Contenido |
|------|-----------|
| **Dinámica** | Newton-Euler 6DOF · cuaterniones · tensor de inercia con producto Ixz · acoplamiento inercial · RK4 a 240 Hz |
| **Aerodinámica** | Sustentación de vórtice (Polhamus) hasta 40° de α · rotura de vórtice · resistencia parásita, inducida, de onda y por derrape · efecto suelo · corrección de compresibilidad DATCOM |
| **Atmósfera** | ISA hasta 32 km · TAS/CAS/EAS/GS/Mach · Rayleigh supersónico en el Pitot · viscosidad de Sutherland · Reynolds |
| **Propulsión** | 2×AL-41F1 · lapso con altitud · efecto ram · ahogo de toma a Mach 2,1 · postcombustión · inercia de rotor · EGT · consumo |
| **Térmica** | Temperatura de remanso · convección turbulenta · radiación T⁴ · límite estructural |
| **Control** | Fly-by-wire por inversión dinámica · limitadores de α y de G · compensación de viraje · coordinación automática · empuje vectorial 3D mezclado con presión dinámica |
| **Tierra** | Coriolis · efecto Eötvös · gravedad variable con la altura |
| **Entorno** | Perfil logarítmico de viento · espiral de Ekman · turbulencia de Dryden · térmicas · terreno procedural con costa, río, volcán y cordillera |
| **Suelo y agua** | Tren de tres puntos muelle-amortiguador · neumáticos con ángulo de deriva · rueda de morro direccionable · tres modos de freno · portaaviones · el mar es una superficie, no el fondo |
| **Armamento** | Cañón GSh-30-1 con balística real · misil R-77 con navegación proporcional · trazadoras y explosiones |
| **Luz** | Posición solar astronómica · masa de aire · dispersión de Rayleigh · perspectiva aérea · cielo cubierto sin sombras · ciclo día/noche |
| **Clima visible** | Nubes que viajan con el viento · lluvia a velocidad terminal · relámpagos · campo de viento |
| **Piloto** | Acumulación de exposición a G · velo gris, visión en túnel y G-LOC |

---

## Controles esenciales

`F1` muestra la lista completa en pantalla.

| Tecla | Acción |
|-------|--------|
| `W` `S` `A` `D` `Q` `E` | Cabeceo · alabeo · guiñada |
| `↑` `↓` · `Mayús` | Gas · postcombustión (con el gas a tope) |
| `G` `V` `B` | Tren · flaps · aerofreno |
| `Espacio` | Freno de rueda · **doble pulsación** = freno de estacionamiento |
| `Enter` · `Mayús`+`Enter` | Cañón · misil R-77 |
| **`F`** | **Desconectar el fly-by-wire** (pruébalo) |
| **`X`** | **Limitador de α: normal → supermaniobra → desconectado** (cobra) |
| `T` `K` | Empuje vectorial · fallo de motor |
| `C` · ratón · rueda | Cámara · mirilla · campo de visión |
| `H` `J` `F7` | Vectores de fuerza · traza · campo de viento |
| `M` `Y` `Tab` | Mapa · radar · alcance del radar |
| `I` · `1`-`4` | Panel de datos · sus páginas |
| `O` | Ajustes sin salir del vuelo |
| `P` `[` `]` | Pausa · cámara lenta · tiempo normal |
| `N` | Meteorología |
| `F1` · `Esc` | Ayuda · menú |

---

## El experimento de un minuto

1. Arranca y elige **INICIO EN EL AIRE**.
2. Pulsa `H` (vectores) y `C` hasta la cámara **ÓRBITA**.
3. Alabea a 60° y suelta la palanca.
4. Mira `VERTICAL nz` en el panel: **2,00 g**.
5. Comprueba: 1/cos(60°) = 2,00.

Acabas de ver la ecuación fundamental del viraje resuelta por un integrador
que no la conoce.

Después pulsa **`F`** y observa lo que pasa cuando un avión con estabilidad
relajada se queda sin computadora.

---

## Documentación

El curso completo está en [`docs/`](docs/README.md):

| | |
|---|---|
| [00 · Matemáticas](docs/vol-00-matematicas.md) | Vectores, rotaciones, derivadas, cuaterniones, RK4. Desde cero. |
| [01 · Fundamentos](docs/vol-01-fundamentos.md) | Marcos de referencia. Qué es "arriba" en un avión invertido. |
| [02 · Atmósfera](docs/vol-02-atmosfera.md) | Por qué se vuela distinto a 10 km. |
| [03 · Aerodinámica](docs/vol-03-aerodinamica.md) | Sustentación, resistencia, pérdida. |
| [04 · Estabilidad](docs/vol-04-momentos-y-estabilidad.md) | Por qué este avión es inestable a propósito. |
| [05 · 6DOF](docs/vol-05-cuerpo-rigido-6dof.md) | Las ecuaciones que se integran. |
| [06 · Centrípeta y G](docs/vol-06-fuerzas-ficticias.md) | La parte que casi todo el mundo explica mal. |
| [07 · Propulsión](docs/vol-07-propulsion-y-termica.md) | Más empuje a Mach 1,8 que parado. Y el límite térmico. |
| [08 · Fly-by-wire](docs/vol-08-control-fly-by-wire.md) | Incluye el registro real de la depuración del control. |
| [09 · Entorno](docs/vol-09-entorno.md) | Viento, turbulencia, suelo. |
| [10 · Energía](docs/vol-10-energia-y-maniobra.md) | Por qué el combate aéreo es una guerra por la energía. |
| [11 · Render](docs/vol-11-render-3d.md) | De un vector a dos píxeles. |
| [12 · Experimentos](docs/vol-12-experimentos.md) | 18 experimentos guiados. |
| [13 · Arquitectura](docs/vol-13-arquitectura.md) | Cómo añadir aviones, IA, misiles. |
| [14 · Tierra, luz y clima](docs/vol-14-tierra-luz-y-clima.md) | Neumáticos, ciclo solar, meteorología y la cobra. |
| [15 · Terreno en GPU](docs/vol-15-terreno-gpu-y-muestreo.md) | Anillos de detalle, muestreo y por qué parpadeaba. |
| [16 · Balística y guiado](docs/vol-16-balistica-y-guiado.md) | Trazadoras, navegación proporcional, el misil R-77. |

Los volúmenes 11 y 13 se escribieron para la primera versión, en Python, y
describen su render por software y su estructura de módulos. La física de
todos los demás es la misma que la del C++.

---

## Estructura

```
raylib/
  src/
    core/      física genérica: atmósfera, 6DOF, entorno, mundo, registro
    vehicles/  el Su-57: configuración, aerodinámica, malla
    control/   fly-by-wire y empuje vectorial
    combat/    armas; IA de combate (esqueleto, desconectada)
    sound/     sonido (esqueleto, desconectado: aún no hay muestras)
    view/      render, HUD, terreno, cielo, radar, mapa · no modifica la física
    app/       ventana, estados (carga, menú, ajustes), bucle, configuración
  tests/       pruebas de física y de la cadena de herramientas
docs/          el curso
notocar/       la primera versión, en Python: congelada, no se mantiene
compilar.sh    compilar, volar, probar
```

Las dependencias van siempre en una dirección: `app → view/combat/control →
core`. La física no sabe que existe una ventana, y por eso las pruebas pueden
enlazarla sola.

Los ajustes se guardan en `su57-ajustes.json`, en la carpeta desde la que se
lanza el programa (con `./compilar.sh volar`, en `raylib/build/`). Se pueden
cambiar desde el menú, desde el vuelo con `O` o a mano en el archivo.

---

## Pruebas

```bash
./compilar.sh pruebas
```

Once pruebas que no verifican implementación sino **física**: vuelo
estabilizado, viraje contra la identidad exacta, pérdida, limitadores de α y
de G, reposo en la cubierta, conservación de energía, robustez numérica con
mandos aleatorios, prestaciones (velocidad punta y autonomía con
postcombustión), despegue desde el portaaviones y que el agua sea sólida.

Varias existen por un bug concreto que se escapó sin ellas: un consumo 9,8
veces excesivo por confundir kilopondios con newtons, o un avión que podía
hundirse en el mar hasta tocar el fondo. Están documentadas en el propio
código de las pruebas.

---

## Honestidad sobre los datos

Este simulador es **estructuralmente correcto y aproximado en sus datos**.

Las ecuaciones de Newton-Euler, la atmósfera estándar ISA, la cinemática del
viraje y la conservación de energía son exactas. Los coeficientes
aerodinámicos del Su-57 son *estimaciones razonadas* a partir de su geometría
pública y de aviones comparables: los datos reales no son públicos. Contra
cifras publicadas, el modelo da despegue en 260 m, pérdida a 211 km/h,
Mach 1,72 sostenido a 11 km y Mach 2,18 en ascenso.

**Los mecanismos son reales; los números, plausibles.** Sirve para entender la
física, no para certificar un avión.
