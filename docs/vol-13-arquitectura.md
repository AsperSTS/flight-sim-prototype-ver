# Volumen 13 — Arquitectura del proyecto

> Cómo está organizado el código, por qué así, y qué hay que tocar para añadir
> un avión nuevo, un helicóptero, IA de combate, misiles o sonido.

---

## 13.1 El principio que ordena todo

> **La física genérica no sabe qué aparato está simulando.**

`su57/core/` resuelve Newton-Euler para *un sólido rígido con superficies
aerodinámicas*. No menciona al Su-57 en ninguna línea. Pide los coeficientes,
el motor y la geometría a un **perfil de vehículo** y los usa a través de su
interfaz.

Esto tiene una consecuencia práctica inmediata: **añadir un Comanche no
requiere tocar la física.**

---

## 13.2 El mapa

```
Su57/
├── main.py                 punto de entrada, argumentos de línea de comandos
├── su57/
│   ├── core/               FÍSICA GENÉRICA — no conoce ningún aparato
│   │   ├── vecmath.py      cuaterniones, matrices de rotación
│   │   ├── atmosphere.py   ISA, velocidades, presión dinámica
│   │   ├── dynamics.py     Newton-Euler 6DOF, RK4, contacto con el suelo
│   │   └── environment.py  viento, turbulencia, térmicas, terreno
│   │
│   ├── vehicles/           LOS APARATOS — uno por módulo
│   │   ├── __init__.py     registro + VehicleProfile
│   │   ├── su57.py         config, aerodinámica, motor, térmica, PROFILE
│   │   └── su57_mesh.py    malla alámbrica
│   │
│   ├── control/            LEYES DE MANDO
│   │   └── fbw.py          fly-by-wire por inversión dinámica, TVC
│   │
│   ├── view/               PRESENTACIÓN — no modifica el estado físico
│   │   ├── theme.py        paleta y primitivas de estilo
│   │   ├── geometry.py     contenedor genérico de mallas
│   │   ├── render.py       cámara, proyección, recorte
│   │   ├── sky.py          cielo, estrellas, bandas de color del terreno
│   │   ├── radar.py        minimapa circular
│   │   └── hud.py          HUD y leyenda lateral
│   │
│   └── app/                APLICACIÓN
│       ├── app.py          ventana, máquina de estados, bucle principal
│       ├── states.py       carga, menú, ajustes
│       └── sim.py          simulador de vuelo (un aparato en un mundo)
│
├── tests/smoke.py          10 comprobaciones de física
└── docs/                   este curso
```

### Reglas de dependencia

```
app  ───>  view  ───>  core
 │          │
 └───>  vehicles  ───>  core
 │          │
 └───>  control  ───>  core
```

**Las flechas nunca van al revés.** En concreto:

- `core` no importa nada de `vehicles`, `view` ni `app`.
- `control` no importa `vehicles` (recibe las constantes como argumento).
- `view` no modifica el estado físico: sólo lee.

> **Cómo se detecta una violación.** Cuando `control/fbw.py` importaba
> `vehicles/su57.py` para leer la eficacia de los mandos, apareció un
> **import circular** en cuanto el perfil del vehículo necesitó referenciar la
> ley de control. La solución no fue un truco de importación perezosa: fue
> corregir el diseño. El fly-by-wire ahora recibe la configuración del
> aparato:
>
> ```python
> def __init__(self, config=None):
>     if config is None:                   # sólo el caso por defecto
>         from .. import vehicles
>         config = vehicles.get(vehicles.DEFAULT).config
>     self.CFG = config
> ```
>
> Un import circular casi nunca es un problema de importaciones: es el
> síntoma de una dependencia que no debería existir.

---

## 13.3 El perfil de vehículo

```python
@dataclass
class VehicleProfile:
    key: str                     # "su57"
    name: str                    # "Su-57"
    designation: str             # "FELON"
    kind: str                    # fixed_wing | rotary_wing
    config: object               # constantes físicas y geométricas
    aero: Callable               # fábrica del modelo aerodinámico
    prop: Callable               # fábrica del modelo de propulsión
    thermal: Callable            # fábrica del modelo térmico
    build_mesh: Callable         # devuelve la malla alámbrica
    build_gear: Callable
    control_law: Callable        # fábrica de la ley de mando
    tvc: Callable
    notes: List[str]
```

**Por qué fábricas y no instancias:** cada aparato en vuelo necesita su propio
estado de motor y de temperatura. Cuando existan varios a la vez (IA,
formaciones), cada uno llamará a la fábrica y tendrá su propia instancia.

### El registro

```python
_MODULES = {
    "su57": "su57.vehicles.su57",
    # "comanche": "su57.vehicles.comanche",     <- futuro
}

def get(key): ...        # carga perezosa
def available(): ...
```

Carga perezosa: un aparato que no se usa no se importa. Con veinte aparatos,
el arranque sigue siendo instantáneo.

---

## 13.4 Cómo añadir un avión nuevo

**Tres pasos. Ni uno más.**

### Paso 1 — crear `su57/vehicles/f16.py`

```python
class F16Config:
    span = 9.96
    wing_area = 27.87
    mac = 3.45
    empty_mass = 8_570.0
    fuel_capacity = 3_200.0
    Ixx, Iyy, Izz, Ixz = 12_875.0, 75_674.0, 85_552.0, 1_331.0
    thrust_mil, thrust_ab, engines = 76_300.0, 127_000.0, 1
    n_limit_pos, n_limit_neg = 9.0, -3.0
    gear_contacts = ((3.4, 0.0), (-0.9, -1.1), (-0.9, 1.1))
    Cm_de, Cl_da, Cn_dr = 0.72, 0.13, 0.09
    # ... el resto de constantes que usa core/dynamics.py

class F16Aero:
    def lift_coefficient(self, alpha, mach): ...
    def drag_coefficient(self, cl, alpha, mach, beta, ge, sb, gear, flaps): ...
    def pitching_moment(self, alpha, mach, cl, q_hat, de, flaps): ...
    def lateral_moments(self, beta, p_hat, r_hat, da, dr, alpha, mach): ...

PROFILE = VehicleProfile(key="f16", name="F-16", designation="VIPER", ...)
```

### Paso 2 — registrarlo

```python
_MODULES = {
    "su57": "su57.vehicles.su57",
    "f16":  "su57.vehicles.f16",      # <- una línea
}
```

### Paso 3 — volar

```bash
python3 main.py --vehiculo f16
python3 main.py --lista
```

**Nada más cambia.** Ni la física, ni el HUD, ni el render, ni el menú (que lee
el perfil y muestra su ficha automáticamente).

---

## 13.5 Qué haría falta para un helicóptero

Un helicóptero rompe una hipótesis: la sustentación no viene de un ala fija a
la que le llega el aire por delante, sino de un rotor que genera su propio
flujo. Las diferencias concretas:

| Aspecto | Ala fija | Rotor |
|---------|----------|-------|
| Origen de la sustentación | $\frac12\rho V^2 S C_L$ | empuje del rotor, existe a V = 0 |
| Control de cabeceo | estabilizador | **plato cíclico** (inclina el rotor) |
| Control de guiñada | timón | **rotor de cola** |
| Par de reacción | no existe | el fuselaje quiere girar al revés que el rotor |
| Efecto suelo | reduce inducida | *colchón de aire*, mucho más fuerte |
| Modo peligroso | pérdida | **anillo de vórtices** (descenso vertical rápido) |

**Lo que sí se reutiliza tal cual:**

- Todo `core/dynamics.py`: Newton-Euler no distingue.
- Todo `core/atmosphere.py` y `core/environment.py`.
- Todo `view/`.
- El HUD, cambiando las etiquetas.

**Lo que hay que escribir:** un módulo `vehicles/comanche.py` cuyo modelo de
"aerodinámica" sea en realidad un modelo de rotor (teoría de cantidad de
movimiento + elemento de pala), y una ley de control distinta en
`control/rotorcraft.py`.

El campo `kind = "rotary_wing"` del perfil ya existe para que el resto del
programa pueda ramificar donde haga falta.

---

## 13.6 Los puntos de enganche ya preparados

### Para la IA de combate

`view/radar.py` define un contacto genérico:

```python
@dataclass
class Contact:
    north: float
    east: float
    altitude: float = 0.0
    kind: str = "waypoint"    # friend | hostile | neutral | waypoint | ground
    label: str = ""
    heading: float = 0.0
```

Cuando existan aeronaves controladas por IA, cada una produce un `Contact` y
se empuja a `sim.contacts`. El radar ya sabe dibujarlas con su color, su rumbo
y su anclaje al borde cuando salen de alcance.

**Lo que faltará:** un módulo `ai/` con la máquina de estados del combate. Se
apoyará en el mismo `FlightDynamics` y la misma `FlyByWire` que el jugador,
sólo que las órdenes (`cmd_pitch`, `cmd_roll`, `throttle`) las genere un
algoritmo. Eso es importante: **la IA volará exactamente el mismo avión que
tú**, sin atajos ni física falsa.

### Para el modelo de daños

`Telemetry` ya lleva los indicadores que un modelo de daños necesita leer:
`over_g`, `over_q`, `over_temp`, `gear_load`, `nz`. Y `Propulsion.failed` ya
es una lista por motor.

Un módulo `damage.py` consumiría esos indicadores y degradaría coeficientes:
un ala dañada baja su `Cl_da` y añade un `Cl` asimétrico. La estructura ya
soporta el cambio porque los coeficientes se piden al modelo aerodinámico en
cada paso, no se cachean.

### Para misiles

Un misil **es** un `FlightDynamics` con otro perfil: masa que cae rápido,
empuje enorme y breve, aletas pequeñas. El registro de vehículos ya sirve.
Sólo faltaría un módulo `weapons/` con la ley de guiado (navegación
proporcional) y la gestión del lanzamiento.

### Para el sonido

Todo lo que hace falta ya está en `Telemetry`: `spool`, `ab`, `mach`, `qbar`,
`nz`, `on_ground`, `gear_load`. `sound/sound.cpp` lee la telemetría cada
cuadro y modula volumen, tono y filtros. **No hace falta tocar la física.**
El diseño completo, las cuatro capas y la cola de voz están en el
[Volumen 17](vol-17-sonido.md).

### Para el mundo procedural

`core/environment.py` `Terrain` ya usa ruido de octavas y expone
`height_grid()` vectorizado. Sustituir la suma de senos por *simplex noise* con
mapas de biomas es un cambio local: mientras `height()` y `height_grid()`
sigan existiendo, el render, el radar y el contacto con el suelo funcionan
igual.

---

## 13.7 La máquina de estados de la aplicación

```
        ┌─────────┐
        │  CARGA  │  construye de verdad lo que dice
        └────┬────┘
             ▼
        ┌─────────┐  ◄──── Esc ────┐
        │  MENÚ   │                │
        └──┬───┬──┘                │
     1,2 │   │ 3                   │
         ▼   ▼                     │
   ┌────────┐ ┌──────────┐         │
   │ VUELO  │ │ AJUSTES  │─── Esc ─┘
   └────────┘ └──────────┘
        │                          ▲
        └──────── Esc ─────────────┘
```

Cada estado es una clase con tres métodos: `handle(evento)`, `update(dt)`,
`draw(surf)`. `App` sólo pregunta cuál está activo.

**Añadir una pantalla nueva** (selección de aparato, informe de misión, editor
de escenario) es escribir una clase más. Ni `App` ni el simulador cambian de
forma significativa.

### La pantalla de carga es honesta

```python
def _tasks(self):
    return [
        ("Cargando perfil del aparato", profile),
        ("Construyendo modelo aerodinamico", build_sim),
        ("Tabulando atmosfera estandar", warm_atmosphere),
        ("Generando relieve del terreno", build_terrain),
        ("Calibrando fly-by-wire", ...),
        ("Preparando interfaz", build_menu),
    ]
```

Cada tarea se ejecuta **de verdad**, una por cuadro. La barra refleja trabajo
real, no una animación decorativa mientras el proceso está bloqueado. Y
`warm_atmosphere` no es relleno: precalcula la caché de la atmósfera para las
1 280 alturas posibles, lo que elimina el micro-tirón del primer segundo de
vuelo.

---

## 13.8 Reglas de estilo del proyecto

**Física en SI, siempre.** Metros, kilos, segundos, newtons, radianes. La
conversión a nudos y pies ocurre **sólo** en el momento de dibujar. Nunca hay
unidades mixtas dentro del modelo.

**Los comentarios explican el porqué, no el qué.** `# suma 1 a i` no aporta
nada. `# El exponente 0.85 recoge que la caída de temperatura ayuda un poco`
sí.

**Ningún número mágico sin justificar.** Cada constante lleva su unidad y su
razón de ser al lado.

**Numpy en bloque, Python sólo donde no queda más remedio.** Transformar,
recortar y descartar se hace vectorizado; sólo el trazado final de líneas
—que obliga a llamar a la API de dibujo una vez por segmento— pasa por un
bucle Python.

**Los tests comprueban física, no implementación.** No verifican que
`lift_coefficient` devuelva 0,169; verifican que en un viraje a 60° salga
n = 1/cos(60°). Así se puede reescribir el modelo sin reescribir los tests.

---

## 13.9 Rendimiento actual

Medido a 1600×940 con la escena completa:

| Elemento | Coste |
|----------|-------|
| Física (240 Hz, RK4) | ~2 ms/cuadro |
| Terreno (~2 450 aristas) | ~2 ms |
| Avión + vectores + traza | ~1 ms |
| HUD + leyenda | ~2 ms |
| Radar | ~1 ms |
| Estrellas (1 358) | ~0,5 ms |
| **Total** | **~9 ms** de los 16,7 disponibles |

Marcador real en pantalla: **215-230 fps** sin límite de sincronía.

Hay margen para IA, misiles y daños sin cambiar de enfoque. Si algún día no lo
hubiera, el primer candidato a optimizar es el trazado de líneas, que se puede
agrupar por color y volcar con `pygame.draw.lines`.

---

**Anterior:** [Volumen 12 — Experimentos guiados](vol-12-experimentos.md)
**Siguiente:** [Volumen 14 — Tierra, luz y clima](vol-14-tierra-luz-y-clima.md)
