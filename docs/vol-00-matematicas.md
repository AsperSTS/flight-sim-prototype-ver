# Volumen 00 — Las matemáticas que hacen falta

> Escrito para leerse **antes** que todo lo demás y sin dar nada por sabido.
> Cada herramienta aparece con la pregunta física que la hizo necesaria, no
> al revés. Si algo ya lo sabes, sáltalo: los volúmenes siguientes referencian
> las secciones concretas de aquí.

---

## Índice

1. [Vectores: la idea](#01-vectores-la-idea)
2. [Producto escalar: "¿cuánto va en esta dirección?"](#02-producto-escalar)
3. [Producto vectorial: giros y perpendiculares](#03-producto-vectorial)
4. [Matrices como cambio de punto de vista](#04-matrices)
5. [Derivadas: el ritmo de cambio](#05-derivadas)
6. [Ecuaciones diferenciales: la forma de las leyes físicas](#06-ecuaciones-diferenciales)
7. [Integración numérica: resolverlas con un ordenador](#07-integración-numérica)
8. [Rotaciones y cuaterniones](#08-rotaciones-y-cuaterniones)
9. [Trigonometría útil](#09-trigonometría-útil)
10. [Análisis dimensional y adimensionalización](#10-análisis-dimensional)
11. [Sistemas de primer y segundo orden](#11-sistemas-de-primer-y-segundo-orden)
12. [Interpolación y aleatoriedad](#12-interpolación-y-aleatoriedad)

---

<a name="01-vectores-la-idea"></a>
## 1. Vectores: la idea

### El problema

"El avión va a 250 metros por segundo" no es información suficiente. ¿Hacia
dónde? Subir a 250 m/s y bajar a 250 m/s son cosas muy distintas.

Un **vector** es una cantidad que tiene **magnitud y dirección**. Se escribe
como una lista de números, uno por eje:

$$\mathbf{v} = (v_N,\ v_E,\ v_D) = (180,\ 0,\ -12)$$

Esto significa: 180 m/s hacia el norte, 0 hacia el este, y −12 en la dirección
"abajo" (que como es negativo, significa **12 m/s hacia arriba**).

En el código son simplemente arrays:

```python
vel_ned = np.array([180.0, 0.0, -12.0])
```

### Operaciones básicas

**Suma** — componente a componente. Físicamente: componer movimientos.

$$\mathbf{a} + \mathbf{b} = (a_1+b_1,\ a_2+b_2,\ a_3+b_3)$$

Ejemplo real del simulador: la velocidad respecto al aire es la velocidad
respecto al suelo menos la del viento.

```python
vel_rel = vel - C @ wind
```

**Multiplicación por un número** — estira o encoge sin cambiar la dirección
(salvo que el número sea negativo, que la invierte).

$$3\,\mathbf{v} = (3v_1,\ 3v_2,\ 3v_3)$$

**Módulo (longitud)** — teorema de Pitágoras en tres dimensiones:

$$\|\mathbf{v}\| = \sqrt{v_1^2 + v_2^2 + v_3^2}$$

```python
V = float(np.linalg.norm(vel_rel))     # la velocidad "a secas", en m/s
```

**Vector unitario** — un vector dividido por su módulo. Tiene longitud 1 y
sirve para representar **sólo una dirección**:

$$\hat{\mathbf{v}} = \frac{\mathbf{v}}{\|\mathbf{v}\|}$$

```python
vhat = vh / np.linalg.norm(vh)
```

> **Por qué importa el vector unitario.** Cuando quieres decir "en la
> dirección del movimiento, pero con esta otra magnitud", multiplicas el
> unitario por lo que quieras. Es la forma de separar *hacia dónde* de
> *cuánto*.

---

<a name="02-producto-escalar"></a>
## 2. Producto escalar: "¿cuánto va en esta dirección?"

### La definición

$$\mathbf{a}\cdot\mathbf{b} = a_1b_1 + a_2b_2 + a_3b_3 = \|\mathbf{a}\|\,\|\mathbf{b}\|\cos\theta$$

Da un **número**, no un vector. Ese es todo su carácter.

### Qué significa realmente

Mide **cuánto se parecen dos direcciones**:

| Situación | a · b |
|-----------|-------|
| Apuntan igual | máximo positivo |
| Perpendiculares | **cero** |
| Apuntan al revés | máximo negativo |

Y de ahí la aplicación más útil: **proyectar**. La componente de **a** en la
dirección de **b** (unitario) es:

$$a_{\parallel} = (\mathbf{a}\cdot\hat{\mathbf{b}})\,\hat{\mathbf{b}}$$

Y lo que sobra, la parte **perpendicular**, es:

$$\mathbf{a}_{\perp} = \mathbf{a} - (\mathbf{a}\cdot\hat{\mathbf{b}})\,\hat{\mathbf{b}}$$

### Dónde se usa en el simulador

**Esta fórmula es literalmente cómo se calcula la fuerza centrípeta.** De la
fuerza horizontal total se quita la parte paralela a la velocidad (la que
acelera o frena) y queda la perpendicular (la que curva la trayectoria):

```python
# su57/core/dynamics.py
vhat = vh / vh_n
F_perp = Fh - vhat * float(Fh @ vhat)      # <- proyección ortogonal
t.centripetal = float(np.linalg.norm(F_perp))
```

En numpy, `@` entre dos vectores 1-D es el producto escalar.

> **Comprobación mental.** Si vuelas recto, la fuerza neta horizontal es
> paralela a la velocidad → `F_perp` sale cero → no hay centrípeta → no giras.
> Correcto. Si alabeas, aparece una componente lateral → `F_perp` deja de ser
> cero → giras. La fórmula *es* la física.

---

<a name="03-producto-vectorial"></a>
## 3. Producto vectorial: giros y perpendiculares

### La definición

$$\mathbf{a}\times\mathbf{b} = \begin{pmatrix}
a_2b_3 - a_3b_2\\
a_3b_1 - a_1b_3\\
a_1b_2 - a_2b_1
\end{pmatrix}$$

Da un **vector**, perpendicular a los dos originales, con módulo
$\|\mathbf{a}\|\|\mathbf{b}\|\sin\theta$ y sentido dado por la regla de la
mano derecha.

### Las tres cosas para las que sirve aquí

**1. Momentos (pares de fuerza).** Una fuerza **F** aplicada en un punto
situado en **r** respecto al centro de gravedad produce el momento:

$$\mathbf{M} = \mathbf{r}\times\mathbf{F}$$

Es la generalización de "fuerza por brazo de palanca". El producto vectorial
captura automáticamente que una fuerza aplicada **en línea** con el centro no
gira nada (si **r** y **F** son paralelos, el producto vectorial es cero).

```python
M += np.cross(cp_eff, F_b)      # momento de la reacción del tren
```

**2. Velocidad de un punto de un sólido que gira.** Si el cuerpo gira con
velocidad angular **ω**, un punto situado en **r** se mueve con:

$$\mathbf{v}_{punto} = \mathbf{v}_{cg} + \boldsymbol\omega\times\mathbf{r}$$

```python
v_pt = Ct @ (vel + np.cross(omega, cp_eff))
```

Sin este término, las ruedas del avión no notarían que el avión cabecea, y la
rotación en el despegue sería imposible.

**3. Términos de marco rotante.** Los famosos $-\boldsymbol\omega\times
\mathbf{v}$ (centrípeta/centrífuga) y $-2\boldsymbol\Omega\times\mathbf{v}$
(Coriolis) del Volumen 06.

```python
acc = F_total / m - np.cross(omega, vel)
a_coriolis = -2.0 * np.cross(omega_e_b, vel)
```

### Propiedad que hay que recordar

$$\mathbf{a}\times\mathbf{b} = -(\mathbf{b}\times\mathbf{a})$$

**El orden importa y cambia el signo.** Es la causa número uno de errores de
signo en simulación de vuelo. Si algo gira al revés, invierte el orden y
prueba.

---

<a name="04-matrices"></a>
## 4. Matrices como cambio de punto de vista

### El problema

El peso apunta hacia abajo **en el mundo**. Pero las ecuaciones del avión se
escriben **en ejes del avión**. Si el avión está invertido, "abajo del mundo"
es "arriba del avión". Hace falta una máquina de traducir.

Esa máquina es una **matriz de rotación**.

### Qué es una matriz

Una tabla de números que transforma vectores en vectores:

$$\mathbf{w} = C\,\mathbf{v} \qquad\Longleftrightarrow\qquad
w_i = \sum_j C_{ij}v_j$$

En código: `w = C @ v`.

### La matriz de rotación y sus dos propiedades mágicas

Una matriz de rotación **C** (llamada también DCM, *Direction Cosine Matrix*)
cumple:

**Propiedad 1: conserva longitudes.** $\|C\mathbf{v}\| = \|\mathbf{v}\|$.
Rotar no estira. Por eso rotar la velocidad no cambia la rapidez.

**Propiedad 2: su inversa es su transpuesta.** $C^{-1} = C^{T}$.

Esta segunda propiedad es un regalo computacional enorme: invertir una matriz
3×3 general cuesta decenas de operaciones; transponerla no cuesta **nada**
(sólo reetiquetar filas por columnas).

```python
C  = quat_to_dcm(quat)     # NED  -> cuerpo
Ct = C.T                   # cuerpo -> NED   (gratis)
v_body = C  @ v_ned
v_ned  = Ct @ v_body
```

### Cómo leer una matriz de rotación

**La fila *i* de C es el eje *i* del cuerpo, expresado en coordenadas del
mundo.**

Es decir: `C[0]` es un vector unitario que apunta hacia donde mira el morro,
escrito en (norte, este, abajo). `C[1]` apunta hacia el ala derecha. `C[2]`
hacia la panza.

Esto se usa constantemente. Por ejemplo, la cámara de persecución se coloca
"detrás del avión" así:

```python
offset = Ct @ np.array([-self.chase_dist, 0.0, -self.chase_dist * 0.17])
#              ^ un vector expresado en ejes del avión, traducido al mundo
```

### El ejemplo del peso, resuelto

```python
F_grav = C @ np.array([0.0, 0.0, m * g])
```

El peso **siempre** es `(0, 0, m·g)` en el mundo (recuerda: z hacia abajo). La
multiplicación por C lo pone en ejes del avión. Si el avión está invertido, C
produce automáticamente un vector que apunta al techo de la cabina.

**No hay ningún `if` para el vuelo invertido en todo el simulador.** La matriz
se ocupa. Ese es el poder de elegir bien las herramientas.

---

<a name="05-derivadas"></a>
## 5. Derivadas: el ritmo de cambio

### La idea

La derivada de una magnitud es **la velocidad a la que cambia**.

$$\frac{df}{dt} = \lim_{\Delta t\to 0}\frac{f(t+\Delta t) - f(t)}{\Delta t}$$

Se escribe también con un punto encima: $\dot f$.

Ejemplos directos del simulador:

| Magnitud | Su derivada | Significado |
|----------|-------------|-------------|
| posición | velocidad | m/s |
| velocidad | aceleración | m/s² |
| orientación | velocidad angular | rad/s |
| altura de energía | potencia específica Ps | m/s |

### Por qué toda la física se escribe con derivadas

Porque las leyes de la naturaleza no dicen *dónde está* algo, dicen *cómo
cambia*. Newton no dice "el avión estará aquí"; dice "la aceleración es la
fuerza dividida por la masa". A partir de ahí, tú calculas dónde estará.

### Interpretación práctica que hay que interiorizar

Si conoces la derivada y esperas un tiempo corto `dt`:

$$f(t + dt) \approx f(t) + \dot f\,dt$$

**Todo el simulador es esta línea, aplicada 240 veces por segundo, a trece
números a la vez.** Lo demás son refinamientos para que la aproximación sea
buena.

---

<a name="06-ecuaciones-diferenciales"></a>
## 6. Ecuaciones diferenciales: la forma de las leyes físicas

### Qué son

Una ecuación donde la incógnita es una **función**, y aparece junto a sus
derivadas. La forma general que nos interesa:

$$\dot{\mathbf{y}} = \mathbf{f}(\mathbf{y},\ t)$$

En palabras: "dime dónde estás y te digo hacia dónde te mueves".

### El estado

**y** se llama el **vector de estado**: todo lo que hace falta saber del
sistema para predecir su futuro. En este simulador:

```python
pos   = np.array([n, e, d])        #  3 números
vel   = np.array([u, v, w])        #  3
quat  = np.array([qw,qx,qy,qz])    #  4
omega = np.array([p, q, r])        #  3
                                   # ---
                                   # 13 números
```

Y la función **f** es `derivatives()`:

```python
def derivatives(self, pos, vel, quat, omega, ctrl, ...):
    ...
    acc       = F_total / m - np.cross(omega, vel)
    omega_dot = np.linalg.solve(I, M_total - np.cross(omega, I @ omega))
    dpos      = Ct @ vel
    dquat     = quat_derivative(quat, omega)
    return dpos, acc, dquat, omega_dot
```

Entra un estado, sale su derivada. **Eso es toda la física del vuelo.**

### Por qué no se resuelven "a mano"

Para casos sencillos (un péndulo pequeño, una caída libre) hay solución
analítica. Para un avión, con aerodinámica no lineal, motor con inercia,
viento aleatorio y contacto con el suelo, **no existe**. Hay que resolverlas
numéricamente: avanzar paso a paso.

---

<a name="07-integración-numérica"></a>
## 7. Integración numérica: resolverlas con un ordenador

### Método de Euler (el ingenuo)

$$\mathbf{y}_{n+1} = \mathbf{y}_n + h\,\mathbf{f}(\mathbf{y}_n)$$

"Mira hacia dónde vas y avanza en línea recta durante `h` segundos."

Es la traducción literal de la definición de derivada. Y es **malo**, por una
razón concreta: en un sistema que oscila, Euler explícito **añade energía en
cada paso**. Simulando un péndulo, la amplitud crecería hasta el infinito.

### Runge-Kutta de cuarto orden (el que se usa)

La idea: en vez de fiarte de la pendiente inicial, tomas **cuatro muestras**
de la pendiente a lo largo del intervalo y haces una media ponderada.

$$\begin{aligned}
k_1 &= \mathbf{f}(\mathbf{y}_n) &&\text{pendiente al principio}\\
k_2 &= \mathbf{f}(\mathbf{y}_n + \tfrac h2 k_1) &&\text{pendiente en el medio, usando } k_1\\
k_3 &= \mathbf{f}(\mathbf{y}_n + \tfrac h2 k_2) &&\text{pendiente en el medio, refinada}\\
k_4 &= \mathbf{f}(\mathbf{y}_n + h\,k_3) &&\text{pendiente al final}\\[4pt]
\mathbf{y}_{n+1} &= \mathbf{y}_n + \frac h6\left(k_1 + 2k_2 + 2k_3 + k_4\right)
\end{aligned}$$

Los pesos (1, 2, 2, 1)/6 no son arbitrarios: son los que hacen que el
desarrollo de Taylor coincida hasta el término de cuarto orden.

### La comparación que lo justifica

| Método | Error global | Coste por paso |
|--------|--------------|----------------|
| Euler | $O(h)$ | 1 evaluación |
| RK4 | $O(h^4)$ | 4 evaluaciones |

Con RK4, **partir el paso por la mitad divide el error entre 16**. Con Euler,
sólo entre 2. RK4 cuesta 4 veces más por paso pero necesita pasos
muchísimo más grandes para la misma precisión. Gana por goleada.

### Cómo se comprueba que funciona

El simulador incluye un test que apaga el motor y pone la densidad del aire a
cero. En esas condiciones sólo actúa la gravedad, y la energía específica

$$e = \tfrac12 v^2 + g\,h$$

**debe conservarse exactamente**. Cualquier deriva es error puro del
integrador:

```
[OK] energia conservada mejor que 0.5%  ->  deriva max=0.0662 %
```

**0,066 % en 30 segundos de vuelo.** Ese número es el certificado de calidad
del integrador, y lo puedes reproducir tú:

```bash
python3 tests/smoke.py
```

---

<a name="08-rotaciones-y-cuaterniones"></a>
## 8. Rotaciones y cuaterniones

### Primer intento: ángulos de Euler

La forma intuitiva de describir la orientación son tres ángulos:

- **ψ (yaw)**: rumbo
- **θ (pitch)**: cuánto sube el morro
- **φ (roll)**: cuánto está inclinado

Sus ecuaciones de evolución son:

$$\begin{aligned}
\dot\phi &= p + (q\sin\phi + r\cos\phi)\tan\theta\\
\dot\theta &= q\cos\phi - r\sin\phi\\
\dot\psi &= \frac{q\sin\phi + r\cos\phi}{\cos\theta}
\end{aligned}$$

**Mira los denominadores.** Cuando θ = ±90° (morro apuntando al cielo o al
suelo), $\tan\theta\to\infty$ y $\cos\theta\to 0$. La ecuación **explota**.

Se llama **bloqueo de cardán** (*gimbal lock*), y no es un problema teórico: un
Su-57 apunta al cielo constantemente.

### Segundo intento: el cuaternión

Un cuaternión unitario describe una rotación con cuatro números:

$$q = (w,\ x,\ y,\ z), \qquad w^2+x^2+y^2+z^2 = 1$$

**Interpretación geométrica.** Toda rotación en 3D, por complicada que
parezca, es equivalente a **un solo giro de ángulo Θ alrededor de un solo eje
n** (teorema de Euler). El cuaternión guarda justo eso:

$$q = \left(\cos\frac{\Theta}{2},\ \ \mathbf{n}\sin\frac{\Theta}{2}\right)$$

> **¿Por qué la mitad del ángulo?** Porque al aplicar la rotación el
> cuaternión se usa dos veces (una por cada lado: $q\mathbf{v}q^{-1}$), y los
> dos medios ángulos suman el ángulo completo. Es un detalle técnico, pero
> explica el factor 1/2 que aparece en la ecuación de evolución.

### Su ecuación de evolución

$$\dot q = \tfrac12\,q\otimes(0,\ \boldsymbol\omega)$$

Desarrollada en componentes:

$$\begin{aligned}
\dot w &= \tfrac12(-x p - y q - z r)\\
\dot x &= \tfrac12( w p + y r - z q)\\
\dot y &= \tfrac12( w q + z p - x r)\\
\dot z &= \tfrac12( w r + x q - y p)
\end{aligned}$$

**Doce multiplicaciones, ninguna función trigonométrica, ninguna división,
ninguna singularidad.** Compárala con las ecuaciones de Euler de arriba.

```python
# su57/core/vecmath.py
def quat_derivative(q, omega):
    w, x, y, z = q
    p, qq, r = omega
    return 0.5 * np.array([
        -x*p - y*qq - z*r,
         w*p + y*r  - z*qq,
         w*qq + z*p - x*r,
         w*r + x*qq - y*p,
    ])
```

### La renormalización

En aritmética exacta, si $|q| = 1$ al principio, se mantiene siempre. En coma
flotante no: cada paso mete un error diminuto y al cabo de miles de pasos el
cuaternión deja de ser unitario, lo que **deforma el avión**.

La cura es una línea:

```python
self.quat = quat_normalize(self.quat)
```

Una raíz cuadrada y cuatro divisiones por paso. El test lo verifica tras
60 segundos de maniobras violentas con turbulencia:

```
[OK] cuaternion normalizado  ->  |q|=1.000000000
```

### La conversión a matriz

Para transformar vectores hace falta la matriz:

$$C = \begin{pmatrix}
1-2(y^2+z^2) & 2(xy+wz) & 2(xz-wy)\\
2(xy-wz) & 1-2(x^2+z^2) & 2(yz+wx)\\
2(xz+wy) & 2(yz-wx) & 1-2(x^2+y^2)
\end{pmatrix}$$

Y para **mostrar** la orientación al piloto se convierte de vuelta a ángulos
de Euler, que sí son intuitivos:

```python
roll, pitch, yaw = euler_from_quat(self.quat)
```

> **La estrategia completa, resumida:** cuaterniones para calcular, ángulos de
> Euler para enseñar. Cada herramienta donde es buena.

---

<a name="09-trigonometría-útil"></a>
## 9. Trigonometría útil

### Las tres que aparecen todo el rato

$$\sin\theta = \frac{\text{opuesto}}{\text{hipotenusa}}, \qquad
\cos\theta = \frac{\text{adyacente}}{\text{hipotenusa}}, \qquad
\tan\theta = \frac{\sin\theta}{\cos\theta}$$

### Descomponer un vector inclinado

Es **la** operación de la mecánica del vuelo. La sustentación L de un avión
alabeado un ángulo φ se reparte:

$$L_{vertical} = L\cos\phi \qquad L_{horizontal} = L\sin\phi$$

De ahí sale, en tres líneas, toda la teoría del viraje:

$$L\cos\phi = W \ \Rightarrow\ n = \frac{L}{W} = \frac{1}{\cos\phi}$$

$$L\sin\phi = \frac{mv^2}{R} \ \Rightarrow\ R = \frac{v^2}{g\tan\phi}$$

**Números que conviene memorizar:**

| φ | cos φ | 1/cos φ = n |
|---|-------|-------------|
| 0° | 1,00 | 1,00 |
| 30° | 0,866 | 1,15 |
| 45° | 0,707 | 1,41 |
| 60° | 0,500 | **2,00** |
| 75° | 0,259 | 3,86 |
| 84° | 0,105 | 9,57 |

Observa que los primeros 45° casi no cuestan G y los últimos 10 son brutales.
Eso es el comportamiento de 1/cos cerca de 90°.

### `atan2`: la función que evita bugs

`atan(y/x)` no distingue el cuadrante y explota si x = 0. `atan2(y, x)` recibe
las dos componentes por separado y devuelve el ángulo correcto en los cuatro
cuadrantes.

```python
alpha = math.atan2(w, u)                    # ángulo de ataque
hdg   = math.atan2(vel_ned[1], vel_ned[0])  # rumbo de la trayectoria
```

**Usa siempre `atan2` en código de simulación.** Nunca `atan` de un cociente.

### El truco de los ángulos pequeños

Para θ pequeño (en **radianes**):

$$\sin\theta \approx \theta, \qquad \cos\theta \approx 1 - \tfrac{\theta^2}{2}, \qquad \tan\theta \approx \theta$$

A 5° (0,087 rad) el error de $\sin\theta\approx\theta$ es del 0,1 %. Por eso
casi toda la teoría clásica de estabilidad usa aproximaciones lineales: en
vuelo normal los ángulos son pequeños. **El simulador no las usa** (calcula
los senos y cosenos de verdad), y por eso puede simular una cobra de Pugachov
a 60° de ángulo de ataque, donde la teoría lineal fallaría por completo.

---

<a name="10-análisis-dimensional"></a>
## 10. Análisis dimensional y adimensionalización

### Comprobar fórmulas con las unidades

Toda ecuación física debe tener las mismas unidades a ambos lados. Es la
comprobación más barata y más eficaz que existe.

$$F = m\,a \ \Rightarrow\ [\text{N}] = [\text{kg}]\cdot[\text{m/s}^2] \quad\checkmark$$

Y con la sustentación:

$$L = \tfrac12\rho V^2 S\,C_L$$
$$[\text{N}] \stackrel{?}{=} \left[\frac{\text{kg}}{\text{m}^3}\right]\left[\frac{\text{m}^2}{\text{s}^2}\right][\text{m}^2] = \frac{\text{kg}\cdot\text{m}}{\text{s}^2} = [\text{N}] \quad\checkmark$$

Lo que obliga a que $C_L$ sea **adimensional**: un número puro sin unidades.

### Por qué se adimensionaliza

Un ala real produce una fuerza que depende de la densidad, la velocidad, el
tamaño, la forma y el ángulo. Cinco variables. Imposible de tabular.

Pero si defines

$$C_L = \frac{L}{\frac12\rho V^2 S}$$

resulta que $C_L$ **sólo depende de la forma y el ángulo** (y de Mach y
Reynolds). Has metido toda la física del tamaño y la velocidad en el
denominador.

**Esto es lo que hace posible el túnel de viento:** ensayas una maqueta de
1 metro, mides su $C_L$, y ese mismo $C_L$ vale para el avión de 20 metros.

### Frecuencias reducidas

Un caso más sutil. El amortiguamiento en cabeceo depende de la razón de
cabeceo `q`, pero no de `q` a secas: de

$$\hat q = \frac{q\,c}{2V}$$

**Interpretación:** compara lo que gira el avión con lo que tarda el aire en
recorrerlo. A alta velocidad el aire pasa tan rápido que apenas "nota" el
giro; a baja velocidad, sí.

```python
p_hat = p * self.CFG.span / (2.0 * V)
q_hat = q_rate * self.CFG.mac / (2.0 * V)
r_hat = r * self.CFG.span / (2.0 * V)
```

Dividir por V captura ese efecto automáticamente, sin tener que programar
tablas de amortiguamiento en función de la velocidad.

---

<a name="11-sistemas-de-primer-y-segundo-orden"></a>
## 11. Sistemas de primer y segundo orden

Casi todo lo que responde en el simulador —el motor, los actuadores, la
temperatura de la piel, la turbulencia— es uno de estos dos.

### Primer orden: el retardo simple

$$\tau\,\dot x = x_{objetivo} - x$$

"Me acerco al objetivo a una velocidad proporcional a lo que me falta."

Su solución es una **exponencial**:

$$x(t) = x_{obj} + (x_0 - x_{obj})e^{-t/\tau}$$

τ se llama **constante de tiempo**. Reglas prácticas:

| Tiempo transcurrido | Camino recorrido |
|---------------------|------------------|
| 1 τ | 63 % |
| 2 τ | 86 % |
| 3 τ | 95 % |
| 5 τ | 99 % |

**El motor del simulador tiene τ = 2,6 s**, luego pasar de ralentí a máximo
lleva ~8 segundos (3τ). Eso es lo que hace angustiosa una aproximación mal
calculada.

**La forma correcta de integrarlo** (y la que usa el simulador):

```python
self.spool += (throttle - self.spool) * (1.0 - math.exp(-dt / tau))
```

> **Por qué `1 - exp(-dt/τ)` y no `dt/τ`.** La forma exponencial es la
> solución **exacta** para cualquier `dt`, y es incondicionalmente estable:
> aunque `dt` fuera enorme, el resultado se acerca al objetivo sin pasarse.
> La versión lineal `dt/τ` es la aproximación de Euler y **oscila y diverge**
> si `dt > 2τ`. Cuesta lo mismo escribir la buena.

### Segundo orden: el que oscila

$$\ddot x + 2\zeta\omega\,\dot x + \omega^2 x = 0$$

Dos parámetros que lo describen todo:

- **ω** — frecuencia natural (rad/s). Cómo de rápido oscila.
- **ζ** (zeta) — amortiguamiento relativo. **Adimensional.**

| ζ | Comportamiento | Ejemplo |
|---|----------------|---------|
| 0 | Oscila para siempre | Un péndulo ideal |
| 0 < ζ < 1 | Oscila decreciendo | Un coche con amortiguadores |
| ζ = 1 | Vuelve sin oscilar, lo más rápido posible | Ideal para un mando |
| ζ > 1 | Vuelve sin oscilar, lento | Una puerta con retenedor |

**El modo de cabeceo del Su-57 desnudo tiene ζ ≈ 0,06.** Prácticamente cero:
oscilaría unos 25 ciclos antes de calmarse. El criterio militar exige ζ entre
0,35 y 1,30.

**Ese número, 0,06, es la justificación matemática completa del fly-by-wire**
(Volumen 08). No es una comodidad: es lo que hace volable el avión. Y la ley
de control se diseña precisamente para llevar ζ de 0,06 a ~0,72.

### El tren de aterrizaje, resuelto con esto

Un muelle con amortiguador es un sistema de segundo orden:

$$\omega = \sqrt{\frac{k}{m}}, \qquad \zeta = \frac{c}{2\sqrt{km}}$$

Con los valores del simulador (k = 5,2×10⁵ N/m, c = 6,5×10⁴ N·s/m,
m = 28 000 kg):

$$\zeta = \frac{65\,000}{2\sqrt{5{,}2\times10^5 \times 28\,000}} = 0{,}27$$

Subamortiguado: **el avión rebota un poco al aterrizar**. Que es exactamente
lo que hace un avión real.

---

<a name="12-interpolación-y-aleatoriedad"></a>
## 12. Interpolación y aleatoriedad

### Interpolación lineal

Cuando tienes una curva medida en puntos sueltos y necesitas valores
intermedios:

$$y = y_0 + (y_1 - y_0)\frac{x - x_0}{x_1 - x_0}$$

Así se modela la resistencia de onda, que no tiene fórmula analítica decente:

```python
_WAVE_M  = [0.0, 0.80, 0.90, 0.98, 1.05, 1.20, 1.50, 2.00, 2.60]
_WAVE_CD = [0.0, 0.0,  0.005, 0.019, 0.028, 0.026, 0.021, 0.017, 0.015]
cd_wave = float(np.interp(mach, _WAVE_M, _WAVE_CD))
```

También aparece en el recorte de líneas del render, para encontrar dónde un
segmento corta el plano de la cámara:

```python
t = (NEAR - za) / (zb - za)
p_corte = a + t * (b - a)
```

**Es la misma fórmula.** Interpolación lineal en un parámetro.

### Ruido filtrado: la turbulencia

La turbulencia no es ruido blanco: tiene **memoria**. Una ráfaga tarda un
tiempo en pasar. Se modela filtrando ruido blanco con un pasa-bajos:

$$x_{n+1} = \alpha\,x_n + g\,w_n, \qquad \alpha = e^{-dt/\tau}$$

donde $w_n$ es ruido gaussiano de varianza 1.

**El detalle que casi todo el mundo se salta:** la ganancia `g` debe valer

$$g = \sigma\sqrt{1-\alpha^2}$$

**Deducción.** En régimen estacionario la varianza no cambia:

$$\sigma_x^2 = \alpha^2\sigma_x^2 + g^2 \quad\Longrightarrow\quad g^2 = \sigma_x^2(1-\alpha^2)$$

```python
alpha = math.exp(-dt / tau)
gain = sigma * math.sqrt(1.0 - alpha*alpha)
```

Sin esa raíz, **la intensidad de la turbulencia dependería del paso de
integración**: a 240 Hz sería distinta que a 60 Hz. Es la diferencia entre un
modelo estocástico correcto y uno que sólo funciona con un `dt` concreto.

### Ruido procedural: el terreno

Suma de senos de frecuencias crecientes y amplitudes decrecientes
(*octavas*):

```python
amp, freq = 320.0, 1.0/9000.0
for _ in range(5):
    octavas.append((amp, freq, fase_x, fase_y, anisotropía))
    amp  *= 0.48      # cada octava aporta la mitad
    freq *= 2.13      # y tiene el doble de frecuencia
```

Cinco octavas dan relieve a varias escalas: montañas grandes con colinas
encima. La razón 2,13 en vez de 2,0 exacto **evita que las octavas se alineen**
y produzcan patrones repetitivos visibles.

### Muestreo uniforme en una esfera

Para colocar 2 600 estrellas sin que se amontonen en los polos, **no** se
sortean latitud y longitud uniformemente: hay que sortear el **coseno** de la
latitud.

Razón: el área de una banda esférica entre latitudes es proporcional a
$d(\cos\text{lat})$, no a $d(\text{lat})$.

```python
z = rng.uniform(-1.0, 1.0, count)          # <- coseno, no ángulo
theta = rng.uniform(0.0, 2*math.pi, count)
r = np.sqrt(1.0 - z*z)
dirs = np.stack([r*np.cos(theta), r*np.sin(theta), z], axis=1)
```

---

## Resumen: el mapa herramienta → problema

| Herramienta | Resuelve | Volumen donde se usa |
|-------------|----------|----------------------|
| Vectores | Representar magnitudes con dirección | Todos |
| Producto escalar | Proyectar, separar paralelo de perpendicular | 06 (centrípeta) |
| Producto vectorial | Momentos, marcos rotantes | 05, 06 |
| Matrices de rotación | Traducir entre marcos | 01, 05, 11 |
| Derivadas | Escribir leyes físicas | Todos |
| Ecuaciones diferenciales | Newton-Euler | 05 |
| RK4 | Resolverlas sin destruir energía | 05 |
| Cuaterniones | Orientación sin bloqueo de cardán | 01, 05 |
| Trigonometría | Descomponer fuerzas, virajes | 03, 06 |
| Adimensionalización | Coeficientes reutilizables | 02, 03, 04 |
| Primer orden | Motor, actuadores, térmica | 07, 08 |
| Segundo orden | Estabilidad, tren, fly-by-wire | 04, 08 |
| Interpolación | Tablas, recorte de líneas | 03, 11 |
| Ruido filtrado | Turbulencia, terreno | 09 |

---

**Siguiente:** [Volumen 01 — Fundamentos y marcos de referencia](vol-01-fundamentos.md)
