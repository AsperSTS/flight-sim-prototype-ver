# Volumen 08 — Fly-by-wire

> Cómo se pilota un avión que, sin ordenador, no se puede pilotar.
>
> Este volumen incluye el registro real de la depuración del control del
> simulador: el diseño que falló, por qué falló y qué lo arregló. Es la parte
> más instructiva.

---

## 8.1 El problema, en números

Del Volumen 04 salieron dos cifras para el modo de periodo corto del Su-57 a
3 000 m y 220 m/s:

- Frecuencia natural: **ω = 2,3 rad/s** (periodo 2,7 s)
- Amortiguamiento relativo: **ζ ≈ 0,06**

El criterio militar MIL-F-8785C para calidad de vuelo **nivel 1** exige
ζ ∈ [0,35, 1,30].

**ζ = 0,06 significa que el avión oscilaría unos 25 ciclos antes de calmarse.**
Un piloto humano, con su retardo de reacción de ~0,3 s, entraría en resonancia
con esa oscilación y la amplificaría. Es el fenómeno conocido como
**oscilación inducida por el piloto** (PIO), y es cómo se pierden aviones.

El fly-by-wire no es una ayuda: **es lo que hace posible que el avión exista**.

---

## 8.2 Qué es realmente una "ley de control"

En un avión clásico, la palanca está unida a la superficie: mover la palanca
X grados mueve el estabilizador Y grados. En un FBW, la palanca es un
**sensor de intención**. El piloto no pide deflexión: pide una *respuesta*.

| Eje | El piloto pide | Unidades |
|-----|----------------|----------|
| Cabeceo | Factor de carga *n* | g |
| Alabeo | Razón de alabeo *p* | °/s |
| Guiñada | Derrape β | ° (normalmente cero) |

El ordenador decide qué deflexión hace falta para conseguirlo, y de paso
impone los límites de la envolvente. Esto tiene una consecuencia enorme: **el
avión se siente igual a cualquier velocidad y altitud**, porque el ordenador
compensa las diferencias.

---

## 8.3 El diseño que falló (y por qué)

El primer intento del simulador fue un PID clásico con programación de
ganancias:

```python
gain_q = clamp(9000.0 / max(state.qbar, 500.0), 0.06, 1.6)
u_pitch = (1.9*q_err + self._i_pitch - 0.55*state.q) * gain_q
u_pitch += 0.9 * state.alpha * gain_q
```

Resultado real, con el avión en vuelo estabilizado y sin tocar nada:

```
     t   alpha      nz       q    elev    ipit       Cm   pitch
  0.00    0.00   -0.00    0.15   0.000   0.000   0.0120    0.00
  0.50    4.47    1.88    3.75  -0.251   0.005  -0.1782    4.15
  1.00    0.84   -0.06  -19.00   0.169   0.040   0.1590    0.55
  1.50   -0.79   -1.14   35.75   0.469   0.137   0.2892   -1.19
  2.00   -7.65   -3.30  -14.09   0.360   0.207   0.3005   -8.06
  2.50    6.52    3.35 -156.70  -0.625  -0.575  -0.1991    8.21
  CRASH: Rotura estructural por factor de carga
```

Oscilación divergente: 3,75 → −19 → +35 → −156 °/s. El avión se rompió en
2,5 segundos.

### Diagnóstico cuantitativo

En vez de "bajar las ganancias hasta que vaya", conviene calcular cuál
*debería* ser la ganancia.

Para llevar el amortiguamiento de ζ = 0,06 a ζ = 0,7 hace falta añadir un
momento proporcional a −q con constante:

$$2\zeta\omega I_{yy} = 2(0{,}7)(2{,}3)(210\,000) = 676\,000\ \text{N·m/(rad/s)}$$

La eficacia del estabilizador en esas condiciones:

$$\bar q\,S\,c\,C_{m\delta e} = 22\,000 \times 78{,}8 \times 6{,}2 \times 0{,}68 = 7{,}3\times10^6\ \text{N·m}$$

Luego la ganancia de amortiguamiento correcta es:

$$K_d = \frac{676\,000}{7{,}3\times10^6} = 0{,}093$$

**La ganancia que tenía el código era ~1,0. Diez veces demasiado.** Con el
retardo del actuador (0,25 s), una ganancia 10× no sobreamortigua: **desestabiliza**,
porque la corrección llega desfasada.

---

## 8.4 La solución: inversión dinámica

En vez de ajustar ganancias a mano —que dependerían de velocidad, altitud y
masa— se calcula el **momento necesario** y se invierte la aerodinámica para
obtener la deflexión.

### El razonamiento

Quiero que la razón de cabeceo pase de `q` a `q_cmd` en un tiempo característico
τ. Eso exige una aceleración angular:

$$\dot q_{deseado} = \frac{q_{cmd} - q}{\tau}$$

Que exige un momento (segunda ley de Newton para rotación):

$$M_{deseado} = I_{yy}\,\dot q_{deseado}$$

Que exige una deflexión (invirtiendo la relación aerodinámica):

$$\boxed{\ \delta_e = \frac{M_{deseado}}{\bar q\,S\,c\,C_{m\delta e}}\ }$$

```python
eff_pitch = max(qbar * S * CFG.mac * abs(AERO.Cm_de), 1.0)
q_err = q_cmd - state.q
M_des = Iyy * q_err / self.TAU_Q
u_pitch = M_des / eff_pitch
```

### Por qué esto es superior

1. **La ganancia se autoescala.** Dividir por $\bar q$ hace que a alta
   velocidad salga poca deflexión y a baja velocidad mucha. Automáticamente.
   Sin tablas.
2. **Se adapta a la masa.** $I_{yy}$ se recalcula con el combustible restante.
3. **El único ajuste es τ**, que tiene significado físico directo: "cuánto
   tarda el avión en obedecer". No es un número mágico.
4. **Es lo que se hace de verdad** en los FBW modernos (F-35, X-35, la mayoría
   de UAV).

Constantes de tiempo elegidas:

```python
TAU_P = 0.16    # alabeo: el eje más rápido
TAU_Q = 0.30    # cabeceo
TAU_R = 0.55    # guiñada: el más lento, va sobrado de inercia
```

**Comprobación:** con τ_Q = 0,30 s, el amortiguamiento añadido es
$I_{yy}/\tau = 700\,000$ N·m/(rad/s), que da $2\zeta\omega = 3{,}33$ y
**ζ = 0,72**. Justo en el rango de nivel 1. El diseño produce el número
correcto por construcción, no por prueba y error.

---

## 8.5 El segundo fallo: falta el feedforward

Con inversión dinámica el avión ya volaba estable, pero el test del viraje
seguía fallando:

```
[FALLA] n concuerda con 1/cos(alabeo)   -> nz=1.46  teorico=1.87
[FALLA] altitud casi mantenida          -> vs=-56.9 m/s
```

A 57,6° de alabeo daba 1,46 g en vez de 1,87, y descendía a 57 m/s. El avión
caía en espiral.

### El diagnóstico

El lazo era:

```python
q_cmd = 2.2 * G0 * (n_cmd - state.nz) / V     # sólo realimentación
```

En equilibrio, cuando `nz = n_cmd`, sale `q_cmd = 0`, y el lazo lleva `q` a
cero.

**Pero en un viraje nivelado la razón de cabeceo NO es cero.** El avión tiene
que estar subiendo el morro continuamente para no caerse dentro del giro. La
cinemática exacta:

$$q = \frac{g}{V}\left(n_z - \cos\phi\cos\theta\right)$$

Verificación con los números del caso: φ = 57,6°, V = 376 m/s, n = 1,87:

$$q = \frac{9{,}81}{376}(1{,}87 - 0{,}536) = 0{,}0348\ \text{rad/s}$$

Como el lazo sólo podía generar `q` distinto de cero teniendo error, se
equilibraba con un error permanente:

$$n_{err} = \frac{q\,V}{2{,}2\,g} = \frac{0{,}0348 \times 376}{21{,}6} = 0{,}61$$

Y el déficit observado era 1,87 − 1,46 = **0,41**. Mismo orden. Diagnóstico
confirmado.

### La corrección

Añadir el término de **alimentación directa** (feedforward): calcular la razón
de cabeceo que corresponde al factor de carga pedido, y mandarla directamente.

```python
cos_ref = math.cos(state.roll) * math.cos(state.pitch)
q_ff = G0 * (n_cmd - cos_ref) / V              # alimentación directa
q_cmd = q_ff + 2.2 * G0 * (n_cmd - state.nz) / V   # + realimentación
```

Resultado inmediato:

```
[OK] mantiene 60 gr de alabeo        -> alabeo=60.2 gr
[OK] n concuerda con 1/cos(alabeo)   -> nz=2.01  teorico=2.01
[OK] R concuerda con v^2/(g tan phi) -> R=6140  teorico=6182
[OK] altitud casi mantenida          -> vs=-1.9 m/s
```

### La lección general

> **Un control sólo por realimentación necesita error para actuar.**
>
> Si el estado de equilibrio deseado requiere una acción distinta de cero, el
> lazo se equilibrará con un error permanente. La solución no es subir la
> ganancia (eso desestabiliza): es **calcular la acción de equilibrio por
> anticipado** y dejar que la realimentación corrija sólo la diferencia.

Es la razón por la que casi todo control industrial serio combina
feedforward + feedback, y no sólo PID.

---

## 8.6 La estructura final de la ley de cabeceo

```
Palanca ──> n_cmd ──┬──> q_ff (cinemática exacta)
                    │                    │
   nz medido ───────┴──> error ──> K ────┤
                                         ▼
                                      q_cmd
                                         │
   Limitador de alfa ────> recorta ──────┤
                                         ▼
   q medido ──────────> q_err ──> Iyy/τ ──> M_des
                                              │
                            ÷ (q̄·S·c·Cmδe) ───┤
                                              ▼
                          + integrador ──> δ_elevador
                                              │
                        Actuador (6 rango/s) ─┘
```

### El limitador de ángulo de ataque

Prioridad máxima. Recorta la orden conforme se acerca al límite, no de golpe:

```python
margin = (alpha_max - state.alpha) / (7.0 * D2R)
if margin < 1.0:
    self.alpha_protection = clamp(1.0 - margin, 0.0, 1.0)
    q_cmd = min(q_cmd, margin * 0.9)
```

A 7° del límite empieza a intervenir; en el límite, `q_cmd = 0`. Es una
**rampa**, no un muro: un corte brusco excitaría el modo de periodo corto.

Verificación: [test 4](../raylib/tests/physics_tests.cpp) tira de la palanca a fondo durante
14 s y comprueba el pico de α:

```
[OK] alfa por debajo de 28+3 gr  ->  alfa pico=26.0 gr
```

**26,0° con un límite de 28°.** El limitador funciona con margen.

### El limitador de factor de carga

Dos capas:

```python
n_available = clamp(qbar * S * 1.75 / max(state.weight, 1.0), 0.15, self.n_limit)
```

A baja velocidad no hay 9 G disponibles por mucho que se pida: la palanca
manda el máximo *que el ala puede dar aquí y ahora*.

```
[OK] nz por debajo de 10.5 g  ->  nz pico=8.75 g
```

### Compensación de viraje

```python
phi = clamp(abs(state.roll), 0.0, 1.30)
n_hold = clamp(1.0 / max(math.cos(phi), 0.28), 1.0, 3.2)
```

Con la palanca centrada, el ordenador mantiene la trayectoria, no el factor de
carga. Al alabear, sube automáticamente la G para no perder altura. **Esta
línea es la razón de que puedas alabear a 60° y soltar la palanca sin caerte.**

---

## 8.7 Alabeo y guiñada

### Alabeo: mando en razón

```python
p_max = 250.0*D2R * clamp(1.0 - 0.72*abs(state.alpha)/(35*D2R), 0.15, 1.0)
p_cmd = cmd_roll * p_max
u_roll = (Ixx * (p_cmd - state.p) / self.TAU_P) / eff_roll
```

El recorte con α evita el acoplamiento inercial (Volumen 06 § 6.8): a 35° de
α la razón máxima cae de 250 a 37 °/s.

### Guiñada: coordinación automática

Dos objetivos simultáneos:

**1. Anular el derrape.** β > 0 significa viento por la derecha; se corrige
guiñando a la derecha, luego realimentación positiva:

```python
r_err += 2.4 * state.beta
```

**2. Mantener la razón de guiñada del viraje coordinado:**

$$r_{ideal} = \frac{g}{V}\tan\phi\cos\alpha$$

```python
r_ideal = (G0/V) * math.tan(clamp(state.roll, -1.35, 1.35)) * math.cos(state.alpha)
r_err = r_ideal - state.r
```

Esto es lo que hace que virar sea "poner alabeo y ya". Sin FBW habría que
coordinar con el pedal, y la guiñada adversa de los alerones (Volumen 04) lo
haría contraintuitivo.

Verificación: en el test del viraje, `beta = -0.00°`. Coordinación perfecta.

---

## 8.8 Antiwindup

Si el actuador está al tope y el error persiste, el integrador crece sin
límite. Cuando la saturación cesa, tarda mucho en descargarse y produce un
sobredisparo brutal. Es el **windup del integrador**, uno de los fallos
clásicos del control.

```python
self._i_pitch = clamp(self._i_pitch + q_err * dt * 0.9, -0.55, 0.55)
...
if abs(u_pitch) > 1.0:
    self._i_pitch *= 0.995     # se descarga mientras esté saturado
```

Dos defensas: saturación dura del integrador y descarga activa durante la
saturación.

---

## 8.9 Modelo de actuador

```python
self.actuator_rate = 6.0    # rangos completos por segundo
self.elevator = move_toward(self.elevator, clamp(u_pitch, -1, 1), rate)
```

Un actuador hidráulico real tiene velocidad máxima. Con 6 rangos/s, recorrer
todo el recorrido lleva 167 ms.

**Esto no es un detalle cosmético: es la principal fuente de retardo del lazo,
y por tanto lo que limita la ganancia máxima.** Un simulador que ignore la
dinámica del actuador permitirá ganancias imposibles y dará una sensación de
respuesta falsa.

---

## 8.10 Empuje vectorial

Del Volumen 04: la eficacia aerodinámica va con $\bar q \propto V^2$; el
empuje no depende de V. A baja velocidad, la tobera manda.

```python
self.blend = clamp(1.0 - qbar / 14000.0, 0.0, 1.0)
target_p = elevator * limit * (0.25 + 0.75 * self.blend)
```

| Velocidad (nivel del mar) | q̄ (Pa) | blend | Autoridad de tobera |
|---------------------------|---------|-------|---------------------|
| 80 m/s | 3 900 | 0,72 | 79 % |
| 150 m/s | 13 800 | 0,01 | 26 % |
| 250 m/s | 38 300 | 0,00 | 25 % |

La tobera se usa a fondo cuando hace falta y se retira cuando no. Puedes verlo
en `MEZCLA DE TOBERA` (página 4).

---

## 8.11 El experimento: apagar el FBW

**Tecla `F`.** El código pasa a mando directo:

```python
if not self.enabled:
    self.elevator = move_toward(self.elevator, cmd_pitch, rate)
    ...
```

La palanca manda deflexión, como un avión de 1940.

**Lo que verás:**

- A alta velocidad: el avión empieza a cabecear en una oscilación de ~2,7 s de
  periodo que **crece** en cada ciclo. Es el modo de periodo corto sin
  amortiguar, y es exactamente el ζ = 0,06 calculado al principio.
- Si intentas corregir, casi seguro que empeoras: tu retardo de reacción está
  justo en el peor sitio. Eso es una PIO, y así se pierden aviones reales.
- El aviso `LEY DE MANDO: DIRECTO · SIN LEY DE CONTROL` aparece en rojo.

Vuelve a pulsar `F` y observa cómo el ordenador recupera el avión en menos de
un segundo.

**Este experimento es la mejor forma de entender por qué existe el
fly-by-wire.** No es una comodidad. Es la diferencia entre un avión y un
montón de chatarra cayendo.

---

## 8.12 Qué mirar en el simulador

Página **4 SISTEMAS**, sección `05 MANDOS`:

```
ESTABILIZADOR      ────┼──█─
ALERONES           ───█┼─────
TIMONES            ────┼█────
TOBERA CABECEO     ────┼─█───
TOBERA GUINADA     ────┼─────
LEY DE MANDO           NORMAL  n / p
MEZCLA DE TOBERA           26 %
```

Vuela recto y nivelado **sin tocar nada** y mira esas barras. Se mueven
constantemente. Eso es el ordenador equilibrando el lápiz de punta, 240 veces
por segundo, para que a ti te parezca que el avión "simplemente vuela recto".

---

**Anterior:** [Volumen 07 — Propulsión y térmica](vol-07-propulsion-y-termica.md)
**Siguiente:** [Volumen 09 — Viento, turbulencia y suelo](vol-09-entorno.md)
