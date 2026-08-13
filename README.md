# Су-57 · Simulador de dinámica de vuelo

Un simulador de vuelo escrito para **entender la física de la aeronáutica**,
no para jugar. Todo se dibuja con líneas: ni una textura. El panel de la
izquierda enseña, en números y en tiempo real, cada fuerza que actúa sobre el
avión y de dónde sale.

```bash
python3 main.py
```

Sólo necesita `pygame` y `numpy`.

---

## Qué hace distinto a este simulador

**La física es real y verificable.** No hay animaciones ni atajos. Se integran
las ecuaciones de Newton-Euler en 6 grados de libertad a 240 Hz con
Runge-Kutta de cuarto orden. Los tests comprueban que el resultado coincide con
las identidades analíticas exactas:

```
2. Viraje nivelado y relacion centripeta
  [OK] n concuerda con 1/cos(alabeo)     -> nz=2.01   teorico=2.01
  [OK] R concuerda con v^2/(g tan phi)   -> R=6096    teorico=6141

10. Conservacion de energia (motor y aire apagados)
  [OK] energia conservada mejor que 0.5% -> deriva max=0.0662 %
```

El simulador no conoce esas fórmulas. Emergen de integrar la física.

**Todo lo invisible se hace visible.** Las seis fuerzas se dibujan como
flechas 3D alrededor del avión, con los mismos colores que en el panel. La
separación entre la cruz del morro y el círculo de la trayectoria **es** el
ángulo de ataque, a escala. La pérdida de visión por G se dibuja cerrando la
pantalla desde los bordes.

**Hay un curso completo detrás.** [`docs/`](docs/README.md) contiene 14
volúmenes que explican desde qué es un producto vectorial hasta por qué un
avión no puede volar a Mach 3 aunque le sobre empuje.

---

## Lo que se modela

| Área | Contenido |
|------|-----------|
| **Dinámica** | Newton-Euler 6DOF · cuaterniones · tensor de inercia con producto Ixz · acoplamiento inercial · RK4 a 240 Hz |
| **Aerodinámica** | Sustentación de vórtice (Polhamus) hasta 40° de α · rotura de vórtice · resistencia parásita, inducida, de onda y por derrape · efecto suelo · corrección de compresibilidad DATCOM |
| **Atmósfera** | ISA hasta 32 km · TAS/CAS/EAS/GS/Mach · Rayleigh supersónico en el Pitot · viscosidad de Sutherland · Reynolds |
| **Propulsión** | 2×AL-41F1 · lapso con altitud · efecto ram · ahogo de toma · postcombustión · inercia de rotor · EGT · consumo |
| **Térmica** | Temperatura de remanso · convección turbulenta · radiación T⁴ · límite estructural |
| **Control** | Fly-by-wire por inversión dinámica · limitadores de α y de G · compensación de viraje · coordinación automática · empuje vectorial 3D mezclado con presión dinámica |
| **Tierra** | Coriolis · efecto Eötvös · gravedad variable con la altura |
| **Entorno** | Perfil logarítmico de viento · espiral de Ekman · turbulencia de Dryden · térmicas · terreno procedural |
| **Luz** | Posición solar astronómica · masa de aire · dispersión de Rayleigh · sombreado difuso del terreno · ciclo día/noche |
| **Clima visible** | Nubes con paralaje real · lluvia a velocidad terminal · relámpagos · marcas de viento flotando con el aire |
| **Suelo** | Tren de tres puntos muelle-amortiguador · neumáticos con ángulo de deriva · rueda de morro direccionable con amortiguador · tres modos de freno · ley de control de tierra |
| **Piloto** | Acumulación de exposición a G · velo gris, visión en túnel y G-LOC |

---

## Controles esenciales

| Tecla | Acción |
|-------|--------|
| `W` `S` `A` `D` `Q` `E` | Cabeceo · alabeo · guiñada |
| `Mayús` `Ctrl` `Tab` | Gas · postcombustión |
| `G` `V` `B` `Espacio` | Tren · flaps · aerofrenos · frenos |
| `Espacio` | Freno de rueda · **doble pulsación** = freno de estacionamiento |
| **`F`** | **Desconectar el fly-by-wire** (pruébalo) |
| **`X`** | **Limitador de α: normal → supermaniobra → desconectado** (cobra) |
| `X` `T` `K` | Supermaniobra · empuje vectorial · fallo de motor |
| `C` · trackpad · rueda | Cámara · mirilla · zoom |
| `H` `J` `M` | Vectores de fuerza · traza · radar |
| `1`-`4` | Páginas del panel |
| `P` `[` `]` | Pausa · cámara lenta · tiempo normal |
| `N` | Meteorología |
| `F1` · `Esc` | Manual · menú |

---

## El experimento de un minuto

1. Arranca, elige **INICIO EN EL AIRE**.
2. Pulsa `H` (vectores) y `C` hasta la cámara **ORBITA**.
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

---

## Estructura

```
su57/
  core/       física genérica — no conoce ningún aparato
  vehicles/   los aparatos, uno por módulo, con registro
  control/    leyes de mando
  view/       render, HUD, cielo, radar — no modifica la física
  app/        ventana, máquina de estados, bucle
tests/        10 comprobaciones de física
docs/         el curso
```

Las dependencias van siempre en una dirección: `app → view/vehicles/control →
core`. La física nunca importa nada de arriba.

### Añadir un aparato

Tres pasos, ninguno toca la física:

1. Crear `su57/vehicles/f16.py` con su configuración, sus modelos y un
   `PROFILE`.
2. Añadir una línea al registro de `su57/vehicles/__init__.py`.
3. `python3 main.py --vehiculo f16`

Detalles en el [Volumen 13](docs/vol-13-arquitectura.md).

---

## Tests

```bash
python3 tests/smoke.py
```

Diez pruebas que no verifican implementación sino **física**: vuelo
estabilizado, viraje contra la identidad exacta, pérdida, limitadores de α y
de G, aceleración transónica, reposo en pista, despegue, robustez numérica
frente a 60 s de mandos aleatorios con turbulencia, y conservación de energía.

---

## Honestidad sobre los datos

Este simulador es **estructuralmente correcto y aproximado en sus datos**.

Las ecuaciones de Newton-Euler, la atmósfera estándar ISA, la cinemática del
viraje y la conservación de energía son exactas. Los coeficientes
aerodinámicos del Su-57 son *estimaciones razonadas* a partir de su geometría
pública y de aviones comparables: los datos reales no son públicos.

**Los mecanismos son reales; los números, plausibles.** Sirve para entender la
física, no para certificar un avión.

---

## Estado y siguiente

Funcionando: física completa · fly-by-wire · HUD y panel · menú y ajustes ·
cielo con estrellas · terreno coloreado por altura · radar · registro de
vehículos.

Preparado para: IA de combate (el radar ya tiene contactos tipificados),
modelo de daños (la telemetría ya expone los indicadores), misiles (son otro
perfil de vehículo), sonido (la telemetría basta), mundo procedural
(`height_grid()` ya está vectorizado).
