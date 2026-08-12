# Volumen 04 — Momentos y estabilidad

> Las fuerzas dicen a dónde va el avión. Los momentos dicen hacia dónde
> apunta. Y la estabilidad decide si necesitas un ordenador para no morir.

---

## 4.1 Los tres momentos

Un momento es una fuerza aplicada con un brazo de palanca: $\mathbf{M} =
\mathbf{r} \times \mathbf{F}$. Alrededor del centro de gravedad hay tres:

| Momento | Eje | Nombre | Coeficiente | Longitud de referencia |
|---------|-----|--------|-------------|------------------------|
| **L** | x | alabeo (*roll*) | $C_l$ | envergadura *b* |
| **M** | y | cabeceo (*pitch*) | $C_m$ | cuerda media *c* |
| **N** | z | guiñada (*yaw*) | $C_n$ | envergadura *b* |

Adimensionalizados igual que las fuerzas:

$$L = \bar q\,S\,b\,C_l \qquad M = \bar q\,S\,c\,C_m \qquad N = \bar q\,S\,b\,C_n$$

> **Ojo con la notación.** La *L* de sustentación (*Lift*) y la *L* de alabeo
> (*roLL*) son distintas y ambas son estándar. En el código se llaman `lift` y
> `L_m` para que no haya confusión.

---

## 4.2 Centro aerodinámico y margen estático

### El centro aerodinámico

Existe un punto del ala, aproximadamente al 25 % de la cuerda, donde el
momento aerodinámico **no depende del ángulo de ataque**. Se llama **centro
aerodinámico** (*ac*). Es una propiedad notable y muy útil: permite tratar
toda la aerodinámica como "una fuerza aplicada en el ac más un momento
constante".

### El margen estático

El **margen estático** es la distancia entre el centro aerodinámico y el
centro de gravedad, medida en cuerdas:

$$SM = \frac{x_{ac} - x_{cg}}{c}$$

Y la derivada de estabilidad más importante de toda la aeronáutica es:

$$\boxed{\ C_{m\alpha} = -C_{L\alpha}\cdot SM\ }$$

**El signo de $C_{m\alpha}$ lo decide todo:**

| $C_{m\alpha}$ | CG respecto al ac | Comportamiento |
|---------------|-------------------|----------------|
| **Negativo** | CG **delante** del ac | **Estable.** Sube α → momento a picar → α baja. Se autocorrige. |
| **Cero** | Coinciden | Neutro. Se queda donde lo dejes. |
| **Positivo** | CG **detrás** del ac | **Inestable.** Sube α → momento a encabritar → α sube más. Diverge. |

### El mecanismo, en palabras

Imagina el avión como una flecha. La punta de flecha (el ac) es donde se
aplica la fuerza del aire; el peso está en el CG. Si el CG está **delante**,
el avión es como una flecha con plumas: cualquier desviación se corrige sola.
Si el CG está **detrás**, es como intentar empujar una cuerda: cualquier
desviación crece.

### El Su-57 es inestable a propósito

```python
static_margin = -0.035   # negativo aquí = INESTABLE (ver nota)
Cm0 = 0.012
```

```python
cm = self.Cm0 + cl * self.static_margin
```

> **Nota sobre el convenio de signo del código.** El simulador implementa
> directamente $C_m = C_{m0} + C_L \cdot k$, luego $C_{m\alpha} =
> C_{L\alpha}\cdot k$. Con $k$ **positivo** el avión es inestable. En el
> código la constante se llama `static_margin` pero entra con este convenio
> directo, así que el valor efectivo se ajusta para dar una estabilidad
> *relajada*: casi neutra, con muy poco amortiguamiento natural. Es
> exactamente el régimen en que el avión es imposible de pilotar a mano pero
> extraordinariamente ágil con computadora.

**¿Por qué querría alguien un avión inestable?**

1. **Agilidad.** Un avión estable *se resiste* a maniobrar: hay que vencer su
   tendencia a volver. Uno inestable *quiere* maniobrar.
2. **Menos resistencia de compensación.** Un avión estable necesita que el
   estabilizador haga fuerza hacia abajo continuamente para equilibrar. Esa
   fuerza hacia abajo hay que compensarla con más sustentación del ala, y eso
   es resistencia inducida extra durante todo el vuelo. Un avión inestable
   puede compensar con fuerza *hacia arriba*: el estabilizador **ayuda** a
   sustentar.
3. **Estabilizadores más pequeños** → menos peso y menos superficie radar.

El precio: **sin computadora se estrella en 1-2 segundos.** Pruébalo con la
tecla `F`.

---

## 4.3 Amortiguamiento: las derivadas de razón

Además de la estabilidad estática (¿qué pasa si me desvío?), está la dinámica
(¿cómo vuelvo?). Las **derivadas de razón** son el amortiguamiento natural:

$$C_m = C_{m0} + C_{m\alpha}\alpha + C_{mq}\hat q + C_{m\delta_e}\delta_e$$

donde $\hat q$ es la razón de cabeceo **adimensionalizada**:

$$\hat q = \frac{q\,c}{2V}$$

> **Por qué se adimensionaliza así.** $\hat q$ es una *frecuencia reducida*:
> compara lo que gira el avión con lo que tarda el aire en recorrerlo. A alta
> velocidad, el aire pasa tan rápido que apenas "nota" el giro; a baja
> velocidad, sí. Dividir por V captura ese efecto automáticamente.

Derivadas del Su-57:

| Derivada | Valor | Significado |
|----------|-------|-------------|
| $C_{mq}$ | −6,2 | Amortiguamiento en cabeceo |
| $C_{lp}$ | −0,32 | Amortiguamiento en alabeo |
| $C_{nr}$ | −0,42 | Amortiguamiento en guiñada |

**Todas negativas** = todas amortiguan. Un valor negativo significa "el momento
se opone al giro".

**Origen físico de $C_{lp}$**: si el avión rola a la derecha, el ala derecha
baja. Al bajar, ve el aire venir "desde abajo": su ángulo de ataque local
aumenta, genera más sustentación, y eso frena el alabeo. El ala izquierda hace
lo contrario. Resultado: un par que se opone. **El ala se amortigua a sí
misma.**

---

## 4.4 Estabilidad lateral-direccional

### Estabilidad de veleta: $C_{n\beta} = +0{,}17$

Si el avión derrapa (β > 0, aire por la derecha), la deriva vertical recibe el
aire de lado y genera fuerza lateral. Como está **detrás** del CG, produce un
momento que gira el morro **hacia** el viento. Igual que una veleta.

Positivo = estable. Es lo que mantiene el morro alineado sin tocar los pedales.

### Efecto diedro: $C_{l\beta} = -0{,}11$

Si el avión derrapa a la derecha, genera un momento de alabeo a la
**izquierda**. Es decir: **derrapar hacia un lado hace alabear hacia el otro**.

Esto acopla los ejes lateral y direccional, y de ese acoplamiento nace el modo
más característico de la dinámica de vuelo.

### El balanceo del holandés (*Dutch roll*)

Combina las dos anteriores en un baile:

1. El avión derrapa a la derecha.
2. $C_{n\beta}$ gira el morro a la derecha (corrige el derrape).
3. Pero $C_{l\beta}$ ha hecho alabear a la izquierda.
4. Ese alabeo genera derrape a la izquierda.
5. Vuelta a empezar por el otro lado.

Resultado: el morro dibuja un **ocho** en el aire mientras las alas se
balancean. Es incómodo y en algunos aviones es divergente.

La cura: un **amortiguador de guiñada** (*yaw damper*), que es exactamente lo
primero que hace el fly-by-wire del simulador. Desconéctalo con `F` a alta
velocidad, mete un golpe de pedal y observa.

### Guiñada adversa: $C_{n\delta_a} = -0{,}008$

Cuando bajas el alerón izquierdo para alabear a la derecha, ese alerón genera
más sustentación **y más resistencia inducida**. La resistencia extra frena el
ala izquierda y el morro se va **hacia la izquierda**: al revés de donde
quieres virar.

Por eso los aviones necesitan pedal coordinado con el alabeo. El FBW lo hace
solo (Volumen 08).

---

## 4.5 Los modos dinámicos

Linealizando las ecuaciones alrededor del vuelo estabilizado aparecen cinco
modos característicos.

### Longitudinales

**Periodo corto (short period)** — 1 a 5 s.
Oscilación rápida en α y q, a velocidad prácticamente constante. Es *el* modo
que define cómo se "siente" el avión. Su frecuencia natural:

$$\omega_{sp} \approx \sqrt{\frac{-M_\alpha}{I_{yy}}}, \qquad M_\alpha = \bar q\,S\,c\,C_{m\alpha}$$

**Cálculo real para el Su-57** a 3 000 m y 220 m/s:

- $\bar q = \frac12 (0{,}909)(220)^2 = 22\,000$ Pa
- $M_\alpha = 22\,000 \times 78{,}8 \times 6{,}2 \times C_{m\alpha}$
- Con $|C_{m\alpha}| \approx 0{,}105$: $M_\alpha \approx 1{,}13\times10^6$ N·m/rad
- $I_{yy} \approx 210\,000$ kg·m²
- $\omega_{sp} = \sqrt{1{,}13\times10^6/210\,000} = 2{,}3$ rad/s → **periodo 2,7 s**

Y el amortiguamiento natural, de $C_{mq}$:

$$2\zeta\omega = \frac{|M_q|}{I_{yy}} \approx \frac{58\,600}{210\,000} = 0{,}28 \ \Rightarrow\ \zeta \approx 0{,}06$$

**ζ = 0,06 es prácticamente nada.** El criterio de calidad de vuelo militar
(MIL-F-8785C) exige ζ entre 0,35 y 1,30. Este avión, desnudo, oscilaría
decenas de ciclos antes de calmarse.

**Ese número, 0,06, es la justificación matemática completa del fly-by-wire.**
No es un lujo: es el sistema que lleva ζ de 0,06 a ~0,9.

**Fugoide (phugoid)** — 30 a 100 s.
Intercambio lento de altura por velocidad, a α casi constante. El avión sube,
se frena, baja, acelera, sube... Es un péndulo energético. Muy poco amortiguado
pero tan lento que el piloto lo corrige sin darse cuenta.

Su periodo tiene una fórmula bellísima e independiente del avión:

$$T_{ph} \approx \frac{\pi\sqrt{2}\,V}{g}$$

A 220 m/s: $T = 99$ s.

### Laterales

- **Alabeo puro (roll subsidence)**: no oscila, sólo decae. Constante de
  tiempo ~0,3 s. Es lo que hace que al soltar la palanca el alabeo se pare.
- **Espiral**: muy lento (decenas de segundos). Suele ser ligeramente
  divergente: si dejas el avión alabeado, la inclinación crece poco a poco y
  acaba en una espiral descendente. Es la causa de muchos accidentes en vuelo
  sin visibilidad.
- **Balanceo del holandés**: el descrito arriba, periodo 2-5 s.

---

## 4.6 El momento de las toberas vectoriales

El Su-57 puede orientar el chorro de sus motores ±16°. El momento que produce:

$$M_{TVC} = T\sin(\delta_{TVC})\cdot x_{arm}$$

Con T = 294 kN (dos motores en postcombustión), $x_{arm}$ = 8,4 m y δ = 16°:

$$M = 294\,000 \times \sin(16°) \times 8{,}4 = 680\,000\ \text{N·m}$$

Comparémoslo con el estabilizador aerodinámico. A **baja velocidad** (80 m/s,
aproximación):

$$M_{aero} = \bar q\,S\,c\,C_{m\delta e} = 3\,900 \times 78{,}8 \times 6{,}2 \times 0{,}68 = 1{,}3\times10^6\ \text{N·m}$$

Comparable. Pero a **velocidad de pérdida profunda** (40 m/s), $\bar q$ cae a
980 Pa y el momento aerodinámico baja a 325 kN·m: **la mitad que el vectorial**.

**Ahí está toda la magia del empuje vectorial:** las superficies aerodinámicas
dependen de $\bar q \propto V^2$ y desaparecen cuando el avión se para. El
empuje no depende de la velocidad en absoluto. Cuando el ala ya no manda, la
tobera sigue mandando.

El simulador mezcla ambos progresivamente:

```python
self.blend = clamp(1.0 - qbar / 14000.0, 0.0, 1.0)
target_p = elevator * limit * (0.25 + 0.75 * self.blend)
```

A alta velocidad la tobera casi no se usa (no hace falta y estresa el motor);
a baja velocidad se usa a fondo. Puedes ver `MEZCLA DE TOBERA` en la página 4
de la leyenda.

---

## 4.7 El efecto giroscópico de los rotores

Cada motor tiene un rotor girando a ~14 000 rpm. Ese rotor tiene un momento
angular $\mathbf{h}$ dirigido a lo largo del eje x.

Cuando el avión rota con velocidad angular **ω**, aparece un momento
giroscópico:

$$\mathbf{M}_{giro} = -\boldsymbol\omega \times \mathbf{h}$$

**Consecuencia concreta:** si cabeceas hacia arriba (q > 0) con $\mathbf{h}$ en
+x, sale un momento en... $-\left(q\,\mathbf{e}_y \times h\,\mathbf{e}_x\right)
= -q h (\mathbf{e}_y\times\mathbf{e}_x) = +qh\,\mathbf{e}_z$: **guiñada**.

Levantas el morro y el avión se va de lado. Es un efecto real, notable en
aviones de hélice grandes y presente aunque pequeño en jets.

```python
h_rot = np.array([self.prop.rotor_momentum, 0.0, 0.0])
M_gyro = -np.cross(omega, h_rot)
```

---

## 4.8 Empuje asimétrico

Si falla un motor (tecla `K`), el otro sigue empujando descentrado 1,35 m:

$$N = T \times 1{,}35$$

Con 147 kN: **198 kN·m** de guiñada constante. Hay que compensar con pedal y
con algo de alabeo hacia el motor bueno. Es una de las emergencias clásicas.

```python
if self.prop.failed[0] != self.prop.failed[1]:
    sgn = 1.0 if self.prop.failed[0] else -1.0
    N_m += sgn * thrust * CFG.engine_arm_y
```

**Experimento:** vuela estabilizado, pulsa `K`, y mira en la página 4 cómo el
timón (`TIMONES`) se desplaza solo para compensar. Después desconecta el FBW
con `F` y comprueba lo que cuesta hacerlo a mano.

---

## 4.9 Qué mirar en el simulador

Página **2 AERO** → `MOMENTO CABECEO Cm`. En vuelo estabilizado debe rondar
cero: el avión está compensado. Tira de la palanca y verás valores de ±0,05.

Página **4 SISTEMAS** → sección `05 MANDOS`. Las cinco barras bipolares
muestran la posición **real** de cada superficie, decidida por la computadora,
no por tu palanca. Vuela estabilizado y observa: verás que se mueven
constantemente aunque tú no toques nada. Eso es el fly-by-wire equilibrando el
lápiz de punta, 240 veces por segundo.

---

**Anterior:** [Volumen 03 — Aerodinámica](vol-03-aerodinamica.md)
**Siguiente:** [Volumen 05 — Cuerpo rígido 6DOF](vol-05-cuerpo-rigido-6dof.md)
