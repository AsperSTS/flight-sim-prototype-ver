# Volumen 14 — Tierra, luz y clima

> Tres sistemas que se añadieron después del núcleo y que comparten un
> principio: **lo que se ve sale del estado físico**, no de un generador
> decorativo aparte.

---

## 14.1 Rodadura en tierra: el modelo de neumático

### El fallo que lo destapó

Con el modelo inicial, un avión rodando por pista con **4 m/s de viento
cruzado** giraba 105° y se desviaba 387 m en 20 segundos. Injugable.

El diagnóstico tuvo tres capas, y cada una enseñó algo:

**Capa 1 — el derrape no estaba acotado.** Con el avión casi parado, casi
toda su velocidad relativa al aire *es* viento, así que β = 73°. Las
derivadas laterales (`Cnβ`, `Clβ`, `CYβ`) son **derivadas**: valen alrededor
de β = 0 y hasta unos 15-20°. Aplicarlas a 73° generaba un par de guiñada
inventado.

La corrección: usar `sen β` en vez de β (coincide en ángulos pequeños y satura
solo) y un factor que decae al desprenderse el flujo.

```python
sb = math.sin(beta)
stall_beta = 1.0 / (1.0 + 2.4 * sb * sb)
Cn = self.Cnbeta * sb * stall_beta * fin_eff * comp
```

**Capa 2 — el fly-by-wire actuaba en tierra.** Ese β de 73° hacía que la ley
de coordinación de viraje mandara timón a fondo, y el **empuje vectorial** lo
convertía en 132 kN·m. El avión se sacaba a sí mismo de la pista.

En tierra el derrape no significa nada: el avión va donde apuntan las ruedas.
Los aviones reales conmutan a una **ley de tierra** en cuanto hay peso sobre
el tren. El simulador ahora hace lo mismo:

```python
def update(self, dt, cmd_pitch, cmd_roll, cmd_yaw, state, on_ground=False):
    if on_ground:
        self._ground_law(dt, cmd_pitch, cmd_roll, cmd_yaw)
        return
```

Y el empuje vectorial se inhibe con peso sobre ruedas.

**Capa 3 — el tren era direccionalmente neutro.** Esta es la parte
interesante, y es un resultado general:

> La fuerza lateral de cada rueda es proporcional a su carga vertical.
> El centro de las cargas verticales está en el centro de gravedad **por
> definición del equilibrio estático**. Luego el momento de guiñada por
> deslizamiento lateral puro es **exactamente cero**, para cualquier
> disposición de tren.

Nada devolvía el rumbo. El weathervaning aerodinámico se integraba sin freno.

La solución es la que usa el hardware real: **el amortiguador del tren de
morro** (*shimmy damper*), más la realimentación de rumbo que llevan los
aviones modernos.

```python
damp = 0.0
if self.tel.on_ground:
    damp = clamp(-self.tel.r * 2.2, -0.6, 0.6)
cmd = clamp(controls.yaw + damp, -1.0, 1.0)
```

**Resultado:** de −105° a −0,00° en calma, y a −28° con brisa (lo que queda es
weathervaning genuino, corregible con el pedal).

### El modelo de neumático

Cada rueda genera fuerza lateral proporcional a su **ángulo de deriva**
(*slip angle*), saturada en μ·Fn:

$$F_{lat} = -\min\left(C_\alpha\,\alpha_{slip},\ \mu_{lat}\right) F_N$$

```python
slip = math.atan2(v_side, abs(v_fwd) + 0.6)
F_side = -clamp(CFG.tire_cornering * slip, -mu_side, mu_side) * Fn
```

Con `tire_cornering = 7.5` y `mu_side = 0.85`, el neumático satura a ~6,5° de
deriva: es el comportamiento real de un neumático de aviación.

Y la fuerza longitudinal usa `tanh` en vez de `sign`:

```python
F_long = -math.tanh(v_fwd / 0.4) * mu_long * Fn
```

Un `sign` produce un salto de signo al cruzar v = 0 y el avión "chirría"
numéricamente. `tanh` pasa suave por cero.

### Verificación

| Escenario | Guiñada en 20 s | Desvío lateral |
|-----------|-----------------|----------------|
| Calma, sin pedal | −0,00° | 0,0 m |
| Brisa, sin pedal | −28,7° | −58,8 m |
| Pedal derecha | **+17,0 °/s** | — |
| Pedal izquierda | **−16,8 °/s** | — |

Simétrico y controlable.

### Los tres frenos

Una sola tecla, tres estados, como en un avión real:

```python
def brake_force(self) -> float:
    return 1.0 if self.parking_brake else self.brakes
```

- **Sin pulsar** — ruedas libres
- **Mantener `Espacio`** — freno de rueda proporcional
- **Doble pulsación** — freno de estacionamiento, enclavado

La rueda de morro **dirige pero no frena**: si frenara, al pisar el freno el
morro se hundiría y el avión daría un latigazo.

---

## 14.2 Luz: el ciclo día/noche

→ [`view/daynight.cpp`](../raylib/src/view/daynight.cpp)

### Posición solar

Astronomía real. Declinación, ángulo horario y latitud:

$$\delta = -23{,}44°\cos\left(\frac{2\pi(d+10)}{365{,}25}\right)$$
$$\sin(el) = \sin\varphi\sin\delta + \cos\varphi\cos\delta\cos H$$

> **El signo de δ importa.** Con el signo positivo, julio salía como
> diciembre y el sol de mediodía se quedaba en 22° de elevación en vez de 67°.
> El coseno vale +1 cerca del 1 de enero, que en el hemisferio norte es
> invierno: declinación **negativa**.

Verificación: latitud 45°, solsticio de verano → 65,2° de elevación al
mediodía (teórico 68,4° al mediodía solar exacto). Solsticio de invierno →
20,2°.

### Masa de aire

Cuanto más bajo el sol, más atmósfera atraviesa su luz. Fórmula de
Kasten-Young:

$$AM = \frac{1}{\sin(el) + 0{,}50572\,(el + 6{,}08)^{-1{,}6364}}$$

| Elevación | Masa de aire |
|-----------|--------------|
| 90° (cenit) | 1,0 |
| 30° | 2,0 |
| 10° | 5,6 |
| 0° (horizonte) | **38** |

### El color del cielo, en una línea

$$\text{cielo} = \underbrace{e^{-\tau_{Rayleigh}\cdot AM}}_{\text{lo que llega}} \times \underbrace{\text{Rayleigh}}_{\text{lo que se dispersa}}$$

```python
tau = RAYLEIGH * clamp(am, 1.0, 26.0) * 0.34
transmitted = np.exp(-tau)
scattered = transmitted * RAYLEIGH
```

**Los dos factores tiran en sentidos opuestos, y por eso el mismo cálculo da
el azul del mediodía y el rojo del ocaso:**

- **Mediodía** (AM ≈ 1,1): apenas hay extinción, manda el Rayleigh, que
  favorece el azul (1/λ⁴).
- **Ocaso** (AM = 26): la extinción ha borrado el azul de la luz que llega, y
  sólo queda rojo que dispersar.

> **Dos errores que costaron encontrar:**
>
> 1. **Aplicar Rayleigh dos veces** (en τ *y* como peso). Atenúa el azul al
>    cuadrado y deja un cielo casi negro a mediodía: (0, 4, 19).
> 2. **Multiplicar hacia el horizonte** en vez de mezclar. Multiplicar satura
>    los canales y deja el horizonte en blanco puro — que es exactamente lo
>    que parecía **niebla a mediodía**.
>
> La corrección: `col = zenith*(1-m) + haze*m`. Mezclar mantiene el color.

Resultado:

| Hora | Cenit | Horizonte |
|------|-------|-----------|
| 07:00 | (42, 81, 131) | (132, 141, 144) |
| 13:00 | (44, 92, 173) | (132, 146, 159) |
| 19:12 | (15, 14, 6) | (85, 68, 58) |
| 22:00 | (0, 1, 2) | (2, 3, 7) |

### El sombreado del suelo

Ley de Lambert, evaluada **por cara** en vez de por píxel:

$$\text{color} = \text{banda} \times \left(\text{ambiente} + \text{difuso}\cdot\max(0,\ \mathbf{N}\cdot\mathbf{L})\right)$$

```python
ndotl = np.clip(self._normals[qi] @ sun, 0.0, 1.0)
```

> Un signo de más aquí deja **todo el terreno en sombra**: el producto sale
> negativo, el clip lo lleva a cero y sólo queda la luz ambiente. Es lo que
> hacía que el suelo se viera casi negro a mediodía.

---

## 14.3 El suelo sólido

### Por qué hacía falta

Con sólo rejilla sobre negro, **el suelo y el cielo eran indistinguibles en
cuanto el avión se inclinaba**. Se perdía por completo la referencia de
horizonte, que es lo primero que un piloto necesita.

Dos añadidos lo resuelven:

**1. Caras rellenas con sombreado.** Cada celda del terreno se pinta con su
color de banda de altura por su iluminación. La rejilla va **encima**: aporta
la escala y la sensación de velocidad que un relleno liso no puede dar.

**2. Plano de horizonte lejano.** La malla detallada cubre unos kilómetros,
pero el horizonte geométrico está mucho más lejos:

$$d_{horizonte} = \sqrt{2 R_T h}$$

A 1 500 m de altura son **138 km**. Entre el borde de la malla y esa línea se
veía cielo, con un corte recto muy visible al inclinar. Ahora se rellena con
un disco a la altura media del terreno, pintado con el color de la bruma para
que se funda con el cielo.

### El coste, y cómo se bajó

| Versión | ms/cuadro | fps |
|---------|-----------|-----|
| Relleno de las 1 156 celdas, descarte dentro del bucle | 23,1 | 43 |
| + descarte vectorizado con numpy | 18,0 | 55 |
| + caras 3×3 (130 polígonos) y rejilla fina encima | **11,9** | **84** |

Dos lecciones, ambas generales:

- **Descartar en bloque, no en el bucle.** Calcular las cajas envolventes de
  todos los polígonos con numpy y filtrar antes de iterar.
- **Separar la malla de relleno de la malla de detalle.** El ojo acepta caras
  gruesas si encima hay líneas finas.

---

## 14.4 Meteorología visible

→ [`view/weather_fx.cpp`](../raylib/src/view/weather_fx.cpp)

Cuatro capas, todas alimentadas del `Environment` real:

### Nubes

Discos irregulares dibujados **en el mundo**, a la altitud real de la base de
nubes. Al tener posición 3D verdadera dan **paralaje correcto**: pasan por
debajo cuando vuelas alto y por encima cuando vuelas bajo. Eso es lo que el
ojo interpreta como "nubes", más que el detalle de su forma.

Se desplazan con el viento. Literalmente: `self.drift += wind_ned[:2] * dt`.

### Lluvia

Partículas recicladas alrededor de la cámara. Lo que **sí** es físico es su
velocidad:

$$\mathbf{v}_{relativa} = \mathbf{v}_{viento} - \mathbf{v}_{avión} + v_{terminal}\hat{\mathbf{z}}$$

Con velocidad terminal de 9 m/s (gota de 2 mm). Desde un avión a 200 m/s, eso
hace que las rayas sean **casi horizontales**, que es exactamente lo que se ve
por la cabina. Y la longitud de la raya es lo que recorre la gota en el tiempo
de exposición del ojo (~1/25 s).

### Relámpagos

Destello global translúcido (un rayo ilumina todo el cielo) más una descarga
generada por **desplazamiento del punto medio**: se parte cada segmento por la
mitad y se desplaza el punto medio aleatoriamente, cinco veces. Es el método
estándar y da la forma correcta.

### Marcas de viento

La respuesta visual a *"¿por qué mi rumbo no coincide con mi trayectoria?"*.

Son trazos anclados **al aire**: se mueven exactamente con el vector viento y
nada más. Su longitud es proporcional a la velocidad del aire, así que se lee
la intensidad del viento sin ningún número. Al volar entre ellas se ve hacia
dónde se desplaza la masa de aire — la magnitud de la que depende toda la
aerodinámica y que en un simulador normal es completamente invisible.

Complementadas por la **rosa de viento** del HUD, que muestra a la vez la
dirección del viento respecto al morro y la **deriva** resultante.

### Los cinco preajustes

| Preajuste | Viento | Turb. | Nubes | Base | Lluvia | Rayos | ΔISA |
|-----------|--------|-------|-------|------|--------|-------|------|
| Cielo despejado | 0 | 0,00 | 0 % | — | — | — | 0 |
| Brisa | 6 m/s | 0,30 | 22 % | 2 100 m | — | — | +5 |
| Día caluroso | 10 m/s | 0,55 | 40 % | 3 000 m | — | — | +25 |
| Lluvia | 14 m/s | 0,62 | 80 % | 1 100 m | 0,7 | 0,15 | −3 |
| Tormenta | 22 m/s | 1,00 | 100 % | 800 m | 1,0 | 1,0 | −10 |

Van juntos porque en la atmósfera real van juntos: una tormenta tiene viento
fuerte **y** turbulencia **y** nubes bajas **y** aire frío.

---

## 14.5 La cobra de Pugachov

El usuario pidió "suficiente control para intentar la famosa cobra". Costó
tres iteraciones, y cada una reveló una limitación distinta.

### Intento 1 — el limitador de G corta antes

Con supermaniobra (α < 42°) entrando a 900 km/h: **α máxima 24,6°**.

A esa velocidad el ala alcanza 9 g mucho antes de llegar a α alta. El
limitador de carga corta primero. La cobra real se hace a ~400 km/h.

### Intento 2 — el techo aerodinámico

Entrando a 400-650 km/h: **α máxima 38-40°**, pitch 58-81°. Mejor, pero no es
una cobra (que alcanza 90-120°).

Ahí el estabilizador está en flujo desprendido y ya no muerde. **Y el empuje
vectorial sólo daba 0,9° de los 16 disponibles**, porque la mezcla dependía
sólo de la presión dinámica — y en una cobra el avión todavía va a 500 km/h.

Corrección: mezclar también por ángulo de ataque.

```python
post_stall = clamp((abs(alpha) - 0.384) / 0.314, 0.0, 1.0)
self.blend = max(by_q, post_stall)
gain = 1.0 + 2.2 * post_stall
```

En el avión real, en régimen post-pérdida el control de cabeceo lo hace
prácticamente sólo el empuje vectorial. **Eso es lo que hace posible la
cobra.**

### Intento 3 — mando directo

Aun así el lazo de factor de carga sólo mandaba un 7 % de estabilizador: cree
que ya está dando la razón de cabeceo pedida.

La solución es la del avión real: **desconectar el limitador da al piloto
autoridad DIRECTA** sobre la superficie.

```python
if self.maneuver_mode == 2:
    u_pitch += cmd_pitch * 0.85
```

La computadora sigue amortiguando; simplemente deja de decidir ella cuánta
autoridad usar.

### El resultado

```
    t    alfa   pitch   km/h   elev    tvc
 0.00    +6.4    +5.0    565  +0.02   +0.1
 0.50   +45.8   +48.2    556  +0.20  +10.3
 1.00  +103.5   +74.1    551  +0.04   +1.8
>>> ALFA MAX 103.5 gr   PITCH MAX 89.1 gr
recuperado: alfa=+11.2  565 km/h  h=2461 m
```

**α = 103°, pitch = 89°, toberas a 16°, y recuperación limpia.** Eso es una
cobra.

### Los tres modos del limitador — tecla `X`

| Modo | Límite de α | Límite de G | Uso |
|------|-------------|-------------|-----|
| **Normal** | 28° | 9 g | Envolvente segura |
| **Supermaniobra** | 42° | 9 g | Combate cerrado |
| **Desconectado** | libre | 11 g | Cobra, kulbit. Bajo tu responsabilidad |

Con el limitador desconectado también se retira la protección de baja
velocidad: si no, impediría justo la maniobra que se quiere hacer (**una cobra
*es* quedarse sin velocidad a propósito**).

### Cómo hacerla

1. `AJUSTES` → TOLERANCIA A LA G = `TRAJE ANTI-G` (o mayor).
2. Pulsa `X` dos veces hasta `LIMITADOR DESCONECTADO`.
3. Estabiliza a **400-550 km/h** a unos 3 000 m.
4. Tira **a fondo durante 1 segundo** — ni más ni menos.
5. Empuja para bajar el morro.
6. Gas al máximo para recuperar velocidad.

---

## 14.6 La protección de baja velocidad

Un bug reportado: *"subo repentinamente, se descompensa y no puedo
recuperarlo"*.

Reproducido: tras un tirón a fondo de 8 s el avión quedaba a **100 m/s con α
clavado en 26°**, cayendo 3 000 m sin responder. El limitador de α impedía
subir más, pero **nada bajaba el morro**.

Un piloto baja el morro para cambiar altura por velocidad. En un Airbus eso se
llama *alpha floor*. Ahora el simulador lo hace:

```python
v_safe = math.sqrt(2.0 * state.weight / max(state.rho * S * 1.45, 1e-3))
self.low_speed = clamp((v_safe * 1.45 - V) / (v_safe * 0.40), 0.0, 1.0)
if self.low_speed > 0.0:
    alpha_max = alpha_max * (1.0 - 0.72 * self.low_speed)
```

La protección entra a 1,45 Vs y llega al máximo a 1,05 Vs.

Y se corrigió un **windup del integrador** que bloqueaba la recuperación
durante segundos: su autoridad ahora se recorta cuando los limitadores actúan,
y se descarga cuatro veces más rápido al saturar.

El indicador `ESTABILIZACION` del panel de cockpit muestra `V-MIN` en rojo
cuando esta protección está actuando.

---

## 14.7 Unidades configurables

→ [`view/units.hpp`](../raylib/src/view/units.hpp)

**La física trabaja siempre en SI.** Este módulo traduce sólo en el último
momento, al dibujar. Nunca al revés: una conversión colada hacia dentro del
modelo produce errores imposibles de rastrear.

| Sistema | Velocidad | Altitud | Vertical |
|---------|-----------|---------|----------|
| Aeronáutico | nudos | pies | ft/min |
| **Métrico** (por defecto) | km/h | metros | m/s |
| Imperial | mph | pies | ft/min |

Las cintas del HUD ajustan además su **paso** para que las marcas caigan en
cifras redondas de la unidad activa, no de la del SI.

---

## 14.8 El panel de cockpit

Cuatro celdas grandes centradas bajo el HUD, con lo que un piloto mira sin
pensar:

```
┌──────────┬──────────┬──────────┬───────────────┐
│ VELOCIDAD│  CARGA   │ ALTITUD  │ ESTABILIZACION│
│   962    │   +1.0   │   1402   │     AUTO      │
│   KM/H   │    G     │    M     │      FBW      │
└──────────┴──────────┴──────────┴───────────────┘
```

La cuarta celda es la que no lleva un avión real y aquí sí importa: dice
**cuánto está interviniendo la computadora**.

| Indicador | Significado |
|-----------|-------------|
| `AUTO` | Todo normal |
| `A-LIM` | El limitador de α está actuando |
| `V-MIN` | Protección de baja velocidad: **baja el morro** |
| `SAT` | Mando saturado: has pedido más de lo que hay |
| `OFF` | Fly-by-wire desconectado |

Con una barra bajo la celda que muestra el grado de intervención.

---

**Anterior:** [Volumen 13 — Arquitectura](vol-13-arquitectura.md)
**Siguiente:** [Volumen 15 — Terreno en GPU](vol-15-terreno-gpu-y-muestreo.md)
**Volver al** [índice](README.md)
