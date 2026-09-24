# Volumen 03 — Sustentación y resistencia

> Aquí está el corazón de todo. Un avión es una máquina para intercambiar
> resistencia por sustentación de la forma más eficiente posible.

---

## 3.1 De dónde sale la sustentación (sin mentiras)

La explicación popular —"el aire recorre más camino por arriba y por eso va
más rápido"— es **falsa**. No hay ninguna razón para que las dos partículas se
reencuentren, y de hecho no lo hacen.

La explicación correcta tiene dos versiones equivalentes:

### Versión Newton (cantidad de movimiento)

El ala desvía aire hacia abajo. Ese aire adquiere una cantidad de movimiento
hacia abajo. Por la tercera ley, el aire empuja el ala hacia arriba:

$$L = \dot{m}\,\Delta v_{\text{abajo}}$$

Simple, correcta, y explica por qué la sustentación necesita ángulo de ataque.

### Versión Euler (presión y circulación)

El aire que rodea el extradós (parte de arriba) sigue una trayectoria curva.
Curvar un flujo exige un gradiente de presión centrípeto, luego la presión
sobre el extradós **cae**. La integral de presión sobre toda la superficie da
la sustentación:

$$L = -\oint p\,(\mathbf{n}\cdot\hat{\mathbf{k}})\,dS$$

Formalizado por el **teorema de Kutta-Joukowski**: $L' = \rho V \Gamma$, donde
Γ es la circulación alrededor del perfil.

Ambas versiones son la misma física vista desde dos sitios. La segunda es la
que usan los métodos de cálculo; la primera es la que hay que tener en la
cabeza.

---

## 3.2 La ecuación fundamental

En vez de calcular presiones, la aerodinámica de ingeniería **adimensionaliza**:

$$\boxed{\ L = \tfrac12 \rho V^2 S\, C_L \qquad D = \tfrac12 \rho V^2 S\, C_D\ }$$

- $\frac12\rho V^2$ = presión dinámica $\bar q$ (Volumen 02)
- $S$ = superficie alar de referencia (78,8 m² en el Su-57)
- $C_L, C_D$ = coeficientes adimensionales

La genialidad de esta forma: **toda la geometría y toda la física del flujo
están metidas en dos números adimensionales**, que dependen sólo de α, β, Mach
y Reynolds. Eso permite ensayar una maqueta en un túnel de viento y aplicar
los resultados al avión real.

---

## 3.3 La pendiente de sustentación

Para un ala de alargamiento infinito, la teoría de perfiles delgados da
$C_{L\alpha} = 2\pi$ por radián. Un ala real da menos, porque el aire escapa
por las puntas.

El **alargamiento** (aspect ratio) es

$$AR = \frac{b^2}{S} = \frac{14{,}1^2}{78{,}8} = 2{,}52$$

Comparación: un planeador tiene AR ≈ 25, un avión de línea ≈ 9, un caza ≈ 3.
El Su-57 tiene **AR = 2,5**, muy bajo. Eso significa: mala eficiencia
subsónica, buena resistencia de onda supersónica, y mucha estructura para
soportar 9 G. Es un compromiso deliberado.

El simulador usa la fórmula **DATCOM** para ala en flecha, válida en subsónico
y supersónico:

$$C_{L\alpha} = \frac{2\pi\,AR}{2 + \sqrt{\dfrac{AR^2\beta^2}{\kappa^2}\left(1+\dfrac{\tan^2\Lambda}{\beta^2}\right) + 4}}$$

con $\beta^2 = |1 - M^2|$ (la **corrección de Prandtl-Glauert**) y Λ la flecha
del borde de ataque (48°).

→ [`vehicles/su57_aero.cpp`](../raylib/src/vehicles/su57_aero.cpp) `lift_curve_slope()`

```python
if mach < 0.95:
    beta2 = max(1.0 - m2, 0.05)
elif mach < 1.05:
    beta2 = 0.05        # transónico: la teoría lineal falla, se acota
else:
    beta2 = m2 - 1.0
```

> **Por qué se acota en transónico.** Cuando M → 1, β² → 0 y la fórmula
> diverge. Físicamente la teoría lineal deja de valer: aparecen ondas de
> choque y el flujo es no lineal. Acotar es reconocer honestamente el límite
> del modelo en vez de propagar un infinito.

---

## 3.4 La sustentación de vórtice: por qué el Su-57 no entra en pérdida a 15°

Un ala recta convencional entra en pérdida a 15-16° de ángulo de ataque: el
flujo se despega del extradós y la sustentación se derrumba.

Un ala **delta con borde de ataque afilado y extensiones de raíz (LERX)**
funciona de otra manera. El flujo no se "despega y ya": se enrolla en un
**vórtice cónico estable** que se adhiere sobre el extradós. El núcleo del
vórtice gira muy rápido, y por tanto tiene **presión muy baja**: succiona el
ala hacia arriba.

Este mecanismo se modela con la **analogía de borde de ataque de Polhamus**:

$$\boxed{\ C_L = \underbrace{K_p \sin\alpha \cos^2\alpha}_{\text{flujo adherido}} + \underbrace{K_v \sin^2\alpha \cos\alpha}_{\text{vórtice}}\ }$$

- El primer término es la sustentación clásica; domina a α pequeño.
- El segundo va como sen²α: es despreciable a α pequeño y **domina a α alto**.

Con esta fórmula el ala sigue generando sustentación hasta 35-40°. Es lo que
permite la **cobra de Pugachov**: el avión levanta el morro más de 90° sin
perder el control.

### La rotura del vórtice

El vórtice no aguanta indefinidamente. Pasado cierto ángulo, el gradiente
adverso de presión lo hace **estallar** (*vortex burst*): el núcleo se
desorganiza, la succión desaparece y la sustentación se derrumba de golpe.

```python
burst_a = (38.0 if mach < 0.6 else 30.0) * D2R
if abs(alpha) > burst_a:
    excess = (abs(alpha) - burst_a) / (18.0 * D2R)
    cl_vor *= math.exp(-2.2 * excess * excess)
    cl_att *= math.exp(-0.9 * excess * excess)
```

Se usa una gaussiana en vez de un corte brusco porque el fenómeno real es
progresivo, y porque una discontinuidad en la derivada haría sufrir al
integrador.

El ángulo de rotura **baja con el Mach** (38° → 30°): a alta velocidad la
compresibilidad desestabiliza el vórtice antes. Por eso las maniobras
post-pérdida sólo se hacen a baja velocidad.

---

## 3.5 La resistencia, descompuesta en sus mecanismos

El simulador separa la resistencia en cuatro mecanismos físicos distintos,
porque cada uno se combate de forma diferente:

$$C_D = \underbrace{C_{D0}}_{\text{parásita}} + \underbrace{C_{Di}}_{\text{inducida}} + \underbrace{C_{Dw}}_{\text{de onda}} + \underbrace{C_{D\beta}}_{\text{derrape}}$$

### 1. Resistencia parásita — el precio de existir

Fricción de piel + resistencia de forma. Depende de la superficie mojada y de
la calidad del acabado, **no** de la sustentación.

`cd0_clean = 0.0195` en configuración limpia. Se le suman:

| Elemento | ΔC_D | Comentario |
|----------|------|------------|
| Tren extendido | +0,021 | **Más que dobla la resistencia parásita** |
| Aerofrenos | +0,055 | Su único trabajo es este |
| Flaps | +0,012 | Precio del extra de sustentación |

> Que el tren cueste más que todo el avión limpio no es una errata. Son dos
> patas y tres ruedas sin carenar en pleno flujo. Por eso lo primero que hace
> un piloto tras despegar es recogerlo.

### 2. Resistencia inducida — el precio inevitable de sustentar

Esta es la más profunda. **Generar sustentación cuesta resistencia,
necesariamente.** No es un defecto de diseño: es una consecuencia de la
conservación de la cantidad de movimiento.

El razonamiento: para sustentar, el ala empuja aire hacia abajo. Ese aire
adquiere energía cinética que sale de algún sitio: del motor. Esa energía
perdida, dividida por la distancia, es una fuerza. Resistencia.

Para distribución elíptica de sustentación:

$$C_{Di} = \frac{C_L^2}{\pi\, AR\, e}$$

con e ≈ 0,82 el factor de Oswald.

**Dos consecuencias enormes:**

- Va con $C_L^2$: al tirar de 4 G, $C_L$ se cuadruplica y la resistencia
  inducida se multiplica por **16**. Por eso virar frena tanto.
- Va con $1/AR$: el AR = 2,5 del Su-57 le da 10 veces más resistencia
  inducida que un planeador. Por eso los cazas no planean.

Además, el ala delta tiene un término extra: cuando la sustentación viene del
vórtice, no se recupera la succión de borde de ataque y el vector fuerza se
inclina hacia atrás:

```python
cdi_vortex = 0.42 * abs(cl) * abs(sin(alpha)) * abs(tan(alpha))
```

**La sustentación de vórtice es cara.** A 30° de α, mantiene el avión en el
aire pero le frena brutalmente. Ese es el compromiso de la supermaniobrabilidad:
ganas puntería, pierdes energía a un ritmo brutal.

### 3. Resistencia de onda — la barrera del sonido

A partir de M ≈ 0,8 aparecen zonas supersónicas locales sobre el ala, que
terminan en **ondas de choque**. Una onda de choque es un salto discontinuo de
presión: disipa energía irreversiblemente. Esa energía la paga el motor.

El simulador la modela con una tabla interpolada:

```python
_WAVE_M  = [0.0, 0.80, 0.90, 0.98, 1.05, 1.20, 1.50, 2.00, 2.60]
_WAVE_CD = [0.0, 0.0,  0.005, 0.019, 0.028, 0.026, 0.021, 0.017, 0.015]
```

Lo importante es la **forma** de la curva:

- **Cero hasta M = 0,8.** El "número de Mach crítico".
- **Pico en M ≈ 1,05.** Ahí $C_{Dw} = 0,028$, más que todo el $C_{D0}$ del
  avión limpio: la resistencia total **se duplica**.
- **Baja después.** Una vez plenamente supersónico, el choque se pega al
  fuselaje y es más eficiente.

Ese pico es la "barrera del sonido". No es una pared física: es una joroba de
resistencia que hay que superar acelerando. Superada, el avión acelera de
nuevo con facilidad. Por eso los aviones supersónicos usan postcombustión para
*cruzar* M = 1 y luego pueden apagarla.

### 4. Resistencia por derrape

$$C_{D\beta} = 1{,}35\,\beta^2$$

Volar de lado es poner el fuselaje de perfil al viento. Cuadrática porque el
área proyectada crece con el ángulo. Es la razón de que los virajes
descoordinados frenen tanto.

---

## 3.6 La polar y la eficiencia L/D

Juntando parásita e inducida:

$$C_D = C_{D0} + \frac{C_L^2}{\pi AR e}$$

Es una parábola: **la polar del avión**. La eficiencia aerodinámica es

$$\frac{L}{D} = \frac{C_L}{C_D}$$

Derivando e igualando a cero, el máximo ocurre cuando la resistencia inducida
**iguala** a la parásita:

$$C_L^* = \sqrt{\pi AR e\, C_{D0}}, \qquad \left(\frac{L}{D}\right)_{max} = \frac{1}{2}\sqrt{\frac{\pi AR e}{C_{D0}}}$$

Para el Su-57:

$$\left(\frac{L}{D}\right)_{max} = \frac{1}{2}\sqrt{\frac{\pi(2{,}52)(0{,}82)}{0{,}0195}} = \frac{1}{2}\sqrt{332} \approx 9{,}1$$

**Interpretación física directa:** con los motores parados, el Su-57 planea
9,1 metros por cada metro que desciende. Un planeador de competición hace 60.
Un Cessna, 10. Un caza es aerodinámicamente mediocre a propósito: prioriza
supersónico y maniobra sobre eficiencia.

Puedes verlo en el simulador: página **2 AERO**, `EFICIENCIA L/D`. Vuela
estabilizado y prueba distintas velocidades: verás que hay una velocidad donde
L/D alcanza el máximo, y a ambos lados baja.

---

## 3.7 Efecto suelo

Cerca del suelo, el ala no puede desarrollar libremente sus vórtices de punta:
el suelo los "refleja". El resultado es que la resistencia inducida **cae**.

$$\frac{C_{Di,\text{suelo}}}{C_{Di,\infty}} = \frac{(16h/b)^2}{1+(16h/b)^2}$$

con h la altura del ala y b la envergadura.

| h/b | Factor | Reducción |
|-----|--------|-----------|
| 0,05 | 0,39 | −61 % |
| 0,10 | 0,72 | −28 % |
| 0,25 | 0,94 | −6 % |
| 1,00 | 1,00 | 0 % |

Para el Su-57 (b = 14,1 m), h/b = 0,1 significa **1,4 m de altura**: justo en
la recogida del aterrizaje.

Es lo que hace que un avión "flote" en la toma: al bajar del último metro, la
resistencia cae de golpe y el avión no quiere aterrizar. Los pilotos noveles
lo sufren.

```python
h_b = max(agl, 0.1) / CFG.span
ge = (16.0*h_b)**2 / (1.0 + (16.0*h_b)**2) if h_b < 1.2 else 1.0
ge = clamp(ge, 0.45, 1.0)
```

**Experimento:** en la página 2 de la leyenda, mira `EFECTO SUELO` durante un
aterrizaje. Pasa de 1,000 a ~0,50 en el último segundo.

---

## 3.8 De ejes viento a ejes cuerpo

L y D están definidos en ejes viento. Newton-Euler se resuelve en ejes cuerpo.
La rotación entre ambos es una composición de α y β:

$$\begin{aligned}
F_x &= -D\cos\alpha\cos\beta - Y\cos\alpha\sin\beta + L\sin\alpha\\
F_y &= -D\sin\beta + Y\cos\beta\\
F_z &= -D\sin\alpha\cos\beta - Y\sin\alpha\sin\beta - L\cos\alpha
\end{aligned}$$

**Comprobación rápida** con α = β = 0: sale $F_x = -D$ (resistencia hacia
atrás ✓), $F_z = -L$ (sustentación hacia arriba, recuerda que z va hacia
abajo ✓).

El término $+L\sin\alpha$ en $F_x$ es interesante: **a ángulo de ataque alto,
parte de la sustentación empuja hacia adelante** en ejes cuerpo. No es energía
gratis: es sólo un cambio de coordenadas.

---

## 3.9 Pérdida: qué es y qué no es

Un avión entra en pérdida cuando **supera el ángulo de ataque crítico**. No
cuando va despacio.

Esto se malinterpreta constantemente. Puedes entrar en pérdida a Mach 0,9 si
tiras lo suficiente de la palanca (*pérdida acelerada*). Y puedes volar muy
despacio sin perder si mantienes α bajo (aunque descendiendo).

**La velocidad de pérdida** sale de imponer $L = W$ con $C_L = C_{L,max}$:

$$V_{\text{pérdida}} = \sqrt{\frac{2\,W}{\rho\,S\,C_{L,max}}}$$

Para el Su-57 a nivel del mar (W = 275 kN, $C_{L,max} \approx 1{,}6$):

$$V = \sqrt{\frac{2 \times 275\,000}{1{,}225 \times 78{,}8 \times 1{,}6}} = 60{,}0\ \text{m/s} = 117\ \text{kt}$$

Y bajo factor de carga n:

$$V_{\text{pérdida}}(n) = V_{\text{pérdida}}(1)\sqrt{n}$$

**A 9 G la velocidad de pérdida se triplica**: 351 kt. Ese es el origen de la
"esquina" del diagrama de maniobra (Volumen 10).

---

## 3.10 Qué mirar en el simulador

Página **2 AERO**:

```
02 ANGULOS AERODINAMICOS
   ANGULO DE ATAQUE  ALFA    +3.33 gr   ███░░░░░░░░░░░░░░░
   DERRAPE  BETA             +0.04 gr
   TRAYECTORIA  GAMMA        -0.42 gr

03 COEFICIENTES
   SUSTENTACION  CL           0.169
   RESISTENCIA   CD          0.0266
     PARASITA  FRICCION+FORMA 0.0195   <- constante
     INDUCIDA  PRECIO...      0.0046   <- crece con CL²
     DE ONDA   CHOQUE...      0.0025   <- aparece sobre M 0.8
   EFICIENCIA  L/D             6.33
```

**Tres cosas que hacer ahora mismo:**

1. Tira de la palanca y mira cómo `INDUCIDA` se dispara mientras `PARASITA` no
   se mueve. Esa es la diferencia entre los dos mecanismos, en directo.
2. Acelera pasando M = 1 y mira aparecer `DE ONDA` de cero a 0,028.
3. Saca el tren (`G`) y mira `PARASITA` saltar de 0,0195 a 0,0405.

---

**Anterior:** [Volumen 02 — La atmósfera](vol-02-atmosfera.md)
**Siguiente:** [Volumen 04 — Momentos y estabilidad](vol-04-momentos-y-estabilidad.md)
