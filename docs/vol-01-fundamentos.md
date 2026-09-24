# Volumen 01 — Fundamentos y marcos de referencia

> Si sólo lees una cosa de todo el curso, que sea este volumen. El 90 % de los
> errores en simulación de vuelo son errores de signo o de marco de referencia,
> no de física.

---

## 1.1 El problema: "arriba" no existe

Pregunta trampa: un avión vuela invertido. ¿Hacia dónde apunta la sustentación?

- Respecto al **suelo**: hacia abajo.
- Respecto al **avión**: hacia el techo de la cabina, como siempre.
- Respecto al **aire que pasa por el ala**: perpendicular al viento relativo,
  como siempre.

Las tres respuestas son correctas. Son tres **marcos de referencia** distintos.
Un vector no tiene sentido hasta que dices en qué marco lo mides.

Por eso lo primero que define un simulador de vuelo son sus marcos.

---

## 1.2 Los cuatro marcos que usa el simulador

### A. Marco NED (North-East-Down) — "el mundo"

Ejes fijos respecto al suelo:

```
  x  →  Norte
  y  →  Este
  z  →  ABAJO  (hacia el centro de la Tierra)
```

**La z apunta hacia abajo.** Esto sorprende a todo el mundo la primera vez,
pero es el estándar universal en aeronáutica, y hay una razón: así el sistema
es *dextrógiro* (regla de la mano derecha) con el norte y el este, que son las
dos direcciones que usa la navegación. Si la z apuntara hacia arriba, el
sistema sería levógiro y todos los productos vectoriales cambiarían de signo.

Consecuencia práctica que verás por todo el código:

```python
altitude = -pos[2]        # la altitud es MENOS la coordenada z
vs = -vel_ned[2]          # subir es velocidad z NEGATIVA
```

En [`core/dynamics.cpp`](../raylib/src/core/dynamics.cpp) la posición se guarda así:

```python
self.pos = np.array([0.0, 0.0, -120.0 - CFG.gear_static_height])
#                    norte  este   z = -(altitud)
```

### B. Marco cuerpo (body) — "el avión"

Ejes pegados al avión, giran con él:

```
  x  →  hacia el morro
  y  →  hacia el ala DERECHA
  z  →  hacia la panza (abajo del avión)
```

De nuevo z hacia abajo, por coherencia con NED.

Las velocidades angulares tienen nombres propios en este marco:

| Símbolo | Eje | Nombre | Positivo significa |
|---------|-----|--------|--------------------|
| `p` | x | **alabeo** (roll) | ala derecha baja |
| `q` | y | **cabeceo** (pitch) | morro sube |
| `r` | z | **guiñada** (yaw) | morro a la derecha |

> **Comprobación del signo de `q`.** Con la regla de la mano derecha, una
> rotación positiva alrededor de **y** lleva el eje **x** hacia... veamos:
> `e_y × e_x = −e_z`. Como **z** apunta hacia abajo, `−e_z` apunta hacia
> arriba. Luego `q > 0` sube el morro. ✓
>
> Este tipo de comprobación de 30 segundos evita horas de depuración. Hazla
> siempre que dudes.

### C. Marco viento (wind) — "el aire"

Alineado con la velocidad **respecto al aire**:

```
  x_w  →  en la dirección del viento relativo
  z_w  →  perpendicular, "hacia arriba" del ala
```

La sustentación y la resistencia se definen **naturalmente en este marco**:
la resistencia es siempre paralela al viento relativo (opuesta), la
sustentación siempre perpendicular. Por eso el código las calcula aquí y
luego las rota al marco cuerpo.

### D. Marco cámara — "la pantalla"

Sólo para dibujar (Volumen 11):

```
  x  →  derecha de la pantalla
  y  →  arriba de la pantalla
  z  →  hacia dentro (profundidad)
```

Aquí la **y sí apunta arriba**, porque es lo que espera la geometría
proyectiva. La conversión está en [`view/renderer.cpp`](../raylib/src/view/renderer.cpp):

```python
self.M = np.array([C[1], -C[2], C[0]])
#                 derecha  arriba  adelante
```

---

## 1.3 Ángulos de ataque y de derrape

Estos dos ángulos conectan el marco cuerpo con el marco viento. Son **las dos
variables más importantes de toda la aerodinámica**.

Sea **v**_rel la velocidad del avión respecto al aire, expresada en ejes
cuerpo, con componentes (u, v, w):

$$\alpha = \arctan\left(\frac{w}{u}\right) \qquad \text{(ángulo de ataque)}$$

$$\beta = \arcsin\left(\frac{v}{V}\right) \qquad \text{(ángulo de derrape)}$$

donde $V = \|\mathbf{v}_{rel}\|$.

**Qué significan en palabras:**

- **α (alfa)**: el ángulo entre el morro y el aire, medido en el plano
  vertical del avión. Es el ángulo con el que el ala "ataca" al aire. Casi
  toda la sustentación depende de él.
- **β (beta)**: el mismo ángulo pero en el plano horizontal. Es "volar de
  lado". En vuelo normal debe ser cero.

**En el simulador puedes verlo dibujado**: en el HUD, la cruz blanca es hacia
dónde apunta el morro y el círculo verde hacia dónde te mueves. La separación
**vertical** entre ambos *es* α. La **horizontal** es β (más la deriva por
viento, ver Volumen 09).

→ [`core/dynamics.cpp`](../raylib/src/core/dynamics.cpp) `_aero_angles()`

```python
def _aero_angles(self, vel_rel):
    u, v, w = vel_rel
    V = float(np.linalg.norm(vel_rel))
    if V < 0.5:
        return 0.0, 0.0, V      # parado no hay ángulo definido
    alpha = math.atan2(w, u if abs(u) > 1e-6 else 1e-6)
    beta = math.asin(clamp(v / V, -1.0, 1.0))
    return alpha, beta, V
```

> **Detalle importante.** `vel_rel` es la velocidad respecto al **aire**, no
> respecto al suelo:
> ```python
> vel_rel = vel - C @ wind
> ```
> El ala no sabe nada del suelo. Sólo siente aire. Si vuelas con 50 m/s de
> viento en cola, tu velocidad sobre el suelo es enorme pero tu ala puede
> estar a punto de entrar en pérdida.

---

## 1.4 Rotaciones: por qué cuaterniones y no ángulos de Euler

### Los ángulos de Euler y su trampa

La forma intuitiva de describir la orientación de un avión son tres ángulos:

- **ψ (yaw / rumbo)**: hacia dónde apunta en el plano horizontal
- **θ (pitch / cabeceo)**: cuánto sube o baja el morro
- **φ (roll / alabeo)**: cuánto está inclinado

Se aplican en ese orden (Z-Y-X). Son perfectos para *mostrar* en pantalla.
Son **inservibles para integrar**, por dos razones:

**Razón 1: el bloqueo de cardán (gimbal lock).** Las ecuaciones de evolución
de los ángulos de Euler son:

$$\dot\phi = p + (q\sin\phi + r\cos\phi)\tan\theta$$
$$\dot\theta = q\cos\phi - r\sin\phi$$
$$\dot\psi = \frac{q\sin\phi + r\cos\phi}{\cos\theta}$$

Mira los denominadores. Cuando θ = ±90° (morro vertical, apuntando al cielo o
al suelo), $\tan\theta \to \infty$ y $\cos\theta \to 0$. **La ecuación
explota.** Y un Su-57 apunta al cielo constantemente.

**Razón 2: coste.** Seis funciones trigonométricas por evaluación, y el
integrador RK4 evalúa cuatro veces por paso, 240 pasos por segundo.

### El cuaternión

Un cuaternión unitario representa una rotación con cuatro números:

$$q = (w,\ x,\ y,\ z), \qquad w^2+x^2+y^2+z^2 = 1$$

Interpretación geométrica: si la rotación es de ángulo Θ alrededor del eje
unitario **n**, entonces

$$q = \left(\cos\frac{\Theta}{2},\ \ \mathbf{n}\sin\frac{\Theta}{2}\right)$$

**No tiene singularidades en ningún sitio.** Puedes girar el avión como
quieras y nunca aparece una división por cero.

Su ecuación de evolución es **lineal** en el cuaternión:

$$\dot{q} = \frac{1}{2}\, q \otimes (0,\ \boldsymbol\omega)$$

donde ⊗ es el producto de cuaterniones. Desarrollada:

$$\begin{aligned}
\dot w &= \tfrac{1}{2}(-x p - y q - z r)\\
\dot x &= \tfrac{1}{2}( w p + y r - z q)\\
\dot y &= \tfrac{1}{2}( w q + z p - x r)\\
\dot z &= \tfrac{1}{2}( w r + x q - y p)
\end{aligned}$$

Doce multiplicaciones y ninguna función trascendente.

→ [`core/vecmath.hpp`](../raylib/src/core/vecmath.hpp) `quat_derivative()`

### La corrección de deriva

En aritmética exacta, si `|q| = 1` al principio, se mantiene. En coma
flotante no: cada paso introduce un error diminuto y al cabo de miles de pasos
el cuaternión deja de ser unitario, lo que distorsiona el avión. La solución
es renormalizar cada paso:

```python
self.quat = quat_normalize(self.quat)
```

Es una raíz cuadrada y cuatro divisiones. Barato y resuelve el problema para
siempre. El [test de robustez](../raylib/tests/physics_tests.cpp) comprueba que tras 60 s de
maniobras violentas `|q| − 1 < 10⁻⁶`.

### Del cuaternión a la matriz de rotación

Para transformar vectores hace falta la matriz `C` que lleva de NED a cuerpo:

$$C = \begin{pmatrix}
1-2(y^2+z^2) & 2(xy+wz) & 2(xz-wy)\\
2(xy-wz) & 1-2(x^2+z^2) & 2(yz+wx)\\
2(xz+wy) & 2(yz-wx) & 1-2(x^2+y^2)
\end{pmatrix}$$

Propiedad clave: **C es ortogonal**, luego $C^{-1} = C^{T}$. Para ir de cuerpo
a NED basta transponer, que es gratis.

```python
C  = quat_to_dcm(quat)     # NED  -> cuerpo
Ct = C.T                   # cuerpo -> NED
v_body = C  @ v_ned
v_ned  = Ct @ v_body
```

**Lectura útil de las filas de C:** la fila *i* de C es el eje *i* del cuerpo
expresado en coordenadas NED. Es decir, `C[0]` es hacia dónde apunta el morro
en el mundo. Esto se usa constantemente.

---

## 1.5 Las leyes de Newton, escritas bien

### Traslación

$$\sum \mathbf{F} = m \frac{d\mathbf{v}}{dt} \Bigg|_{\text{marco inercial}}$$

**"En un marco inercial"** es la letra pequeña que lo cambia todo. El marco
cuerpo *gira*, luego no es inercial. Si escribes la velocidad en ejes cuerpo,
la derivada temporal adquiere un término extra:

$$\frac{d\mathbf{v}}{dt}\Bigg|_{\text{inercial}} = \frac{d\mathbf{v}}{dt}\Bigg|_{\text{cuerpo}} + \boldsymbol\omega \times \mathbf{v}$$

De donde:

$$\boxed{\ \dot{\mathbf{v}}_{\text{cuerpo}} = \frac{\sum\mathbf{F}}{m} - \boldsymbol\omega \times \mathbf{v}\ }$$

Ese término **−ω × v** es la aceleración centrípeta vista desde dentro del
avión. **No es una fuerza**: es lo que aparece por escribir las ecuaciones en
un marco que gira. Todo el Volumen 06 trata sobre él.

```python
acc = F_total / m - np.cross(omega, vel)
```

### Rotación

$$\sum \mathbf{M} = \mathbf{I}\,\dot{\boldsymbol\omega} + \boldsymbol\omega \times (\mathbf{I}\boldsymbol\omega)$$

Despejando:

$$\boxed{\ \dot{\boldsymbol\omega} = \mathbf{I}^{-1}\left[\sum\mathbf{M} - \boldsymbol\omega \times (\mathbf{I}\boldsymbol\omega)\right]\ }$$

El término **ω × (Iω)** es el **acoplamiento inercial**. Produce efectos
sorprendentes y muy reales: si un avión con Ixx pequeño e Izz grande alabea
rápido mientras tiene el morro alto, aparece un momento de guiñada que no ha
pedido nadie. Es lo que mató a varios pilotos de pruebas en los años 50.

```python
I = self.inertia()
omega_dot = np.linalg.solve(I, M_total - np.cross(omega, I @ omega))
```

> Se usa `np.linalg.solve` y no `inv(I) @ ...` porque el tensor tiene el
> producto de inercia Ixz fuera de la diagonal (el avión no es simétrico
> respecto al plano x-y), así que no basta con dividir componente a componente.

---

## 1.6 El tensor de inercia

$$\mathbf{I} = \begin{pmatrix}
I_{xx} & 0 & -I_{xz}\\
0 & I_{yy} & 0\\
-I_{xz} & 0 & I_{zz}
\end{pmatrix}$$

Los ceros vienen de que el avión es simétrico respecto al plano vertical
longitudinal (izquierda = derecha). El término $I_{xz}$ **no** es cero porque
no hay simetría entre arriba y abajo.

Valores del Su-57 en el simulador:

| Momento | Valor (kg·m²) | Significa |
|---------|---------------|-----------|
| Ixx | 31 000 | resistencia a alabear — **pequeña**, por eso rola a 250 °/s |
| Iyy | 182 000 | resistencia a cabecear — 6× mayor: es un avión largo |
| Izz | 202 000 | resistencia a guiñar — la mayor de todas |
| Ixz | 3 100 | acopla alabeo y guiñada |

La razón física de que Ixx sea tan pequeño: la masa está concentrada a lo
largo del fuselaje, cerca del eje x. Alabear es girar sobre ese eje, y la
inercia depende de la masa **por la distancia al cuadrado**.

El simulador escala las inercias con la masa actual, porque un avión con los
depósitos llenos es medio tonelada más "perezoso":

```python
def inertia(self):
    s = self.mass / (CFG.empty_mass + CFG.fuel_capacity * 0.5 + CFG.payload)
    Ixx, Iyy, Izz, Ixz = CFG.Ixx*s, CFG.Iyy*s, CFG.Izz*s, CFG.Ixz*s
```

---

## 1.7 Convenio de signos de los mandos

Este es el punto donde más se equivoca la gente. El simulador adopta una regla
única y la respeta en todas partes:

> **Cada mando es positivo en el sentido de la respuesta que produce.**

| Mando | Símbolo | Positivo significa | Coeficiente |
|-------|---------|--------------------|-------------|
| Estabilizador | `de` | morro **arriba** | `Cm_de = +0.68` |
| Alerones | `da` | alabeo a la **derecha** | `Cl_da = +0.115` |
| Timones | `dr` | morro a la **derecha** | `Cn_dr = +0.085` |

Con este convenio, si la ley de control quiere que el morro suba, manda
`de > 0`, y punto. No hay que recordar si el estabilizador va con el borde de
salida arriba o abajo.

**Cómo se detecta un error de signo aquí:** el avión diverge inmediatamente en
ese eje, o se estabiliza en una actitud absurda. Durante el desarrollo de este
simulador, un signo invertido en la realimentación de α producía exactamente
esto:

```
     t   alpha      nz       q    elev
  0.50    4.47    1.88    3.75  -0.251
  1.00    0.84   -0.06  -19.00   0.169
  1.50   -0.79   -1.14   35.75   0.469
  2.50    6.52    3.35 -156.70  -0.625   <- oscilación divergente
  CRASH: Rotura estructural por factor de carga
```

Oscilación que crece hasta romper el avión en 2,5 segundos. Cuando veas esto,
busca un signo, no un valor.

---

## 1.8 Resumen ejecutable

Todo el volumen en un bloque de código real:

```python
# 1. Estado: dónde está, cómo se mueve, cómo está orientado, cómo gira
pos   = np.array([n, e, -altitud])   # NED, z hacia abajo
vel   = np.array([u, v, w])          # ejes CUERPO
quat  = np.array([qw, qx, qy, qz])   # orientación, |q| = 1
omega = np.array([p, q, r])          # rad/s en ejes cuerpo

# 2. Matrices de cambio de marco
C  = quat_to_dcm(quat)               # NED -> cuerpo
Ct = C.T                             # cuerpo -> NED

# 3. Velocidad respecto AL AIRE (lo único que ve el ala)
vel_rel = vel - C @ wind_ned

# 4. Ángulos aerodinámicos
alpha = atan2(w_rel, u_rel)
beta  = asin(v_rel / V)

# 5. Newton-Euler en ejes cuerpo
acc       = F_total / m - cross(omega, vel)
omega_dot = solve(I, M_total - cross(omega, I @ omega))

# 6. Cinemática
dpos  = Ct @ vel                     # la posición avanza en NED
dquat = quat_derivative(quat, omega)
```

Esas seis líneas son el simulador. Todo lo demás —volúmenes 02 a 10— consiste
en calcular bien `F_total`, `M_total` y `wind_ned`.

---

**Siguiente:** [Volumen 02 — La atmósfera](vol-02-atmosfera.md)
