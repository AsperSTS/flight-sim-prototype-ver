# Volumen 05 — Cuerpo rígido en 6 grados de libertad

> Este volumen es el motor del simulador. Todo lo anterior calcula fuerzas;
> aquí se convierten en movimiento.

---

## 5.1 Qué significa "6 grados de libertad"

Un cuerpo rígido libre en el espacio necesita **seis números** para describir
su posición y orientación:

- 3 de **traslación**: dónde está el centro de gravedad (norte, este, altura)
- 3 de **rotación**: cómo está orientado (alabeo, cabeceo, guiñada)

Y como las ecuaciones son de segundo orden, el **estado** completo necesita el
doble: posición y velocidad de cada uno. En el simulador:

```python
pos   = np.array([n, e, d])        # 3  posición NED
vel   = np.array([u, v, w])        # 3  velocidad en ejes cuerpo
quat  = np.array([qw,qx,qy,qz])    # 4  orientación (3 grados, 4 números)
omega = np.array([p, q, r])        # 3  velocidad angular en ejes cuerpo
```

Trece números en total (el cuaternión usa 4 para 3 grados de libertad, con la
ligadura |q| = 1). A eso se le suman los estados internos: combustible,
inercia del motor, temperatura de la piel, posición de los actuadores.

---

## 5.2 Las ecuaciones completas

### Traslación

$$\dot{\mathbf{v}}_b = \frac{1}{m}\sum\mathbf{F}_b - \boldsymbol\omega\times\mathbf{v}_b$$

### Rotación

$$\dot{\boldsymbol\omega} = \mathbf{I}^{-1}\left[\sum\mathbf{M}_b - \boldsymbol\omega\times(\mathbf{I}\boldsymbol\omega)\right]$$

### Cinemática de posición

$$\dot{\mathbf{p}}_{NED} = C^{T}\mathbf{v}_b$$

### Cinemática de orientación

$$\dot q = \tfrac12\, q\otimes(0,\boldsymbol\omega)$$

Cuatro ecuaciones vectoriales. Eso es todo. → [`core/dynamics.cpp`](../raylib/src/core/dynamics.cpp)
`derivatives()`

```python
acc       = F_total / m - np.cross(omega, vel)
omega_dot = np.linalg.solve(I, M_total - np.cross(omega, I @ omega))
dpos      = Ct @ vel
dquat     = quat_derivative(quat, omega)
return dpos, acc, dquat, omega_dot
```

---

## 5.3 El inventario de fuerzas

`F_total` se compone de cinco contribuciones, todas expresadas en ejes cuerpo:

```python
F_total = F_aero + F_thrust + F_grav + F_earth + F_gear
```

| Término | Origen | Volumen |
|---------|--------|---------|
| `F_aero` | Sustentación, resistencia, fuerza lateral | 03 |
| `F_thrust` | Empuje de los motores, con vectorización | 07 |
| `F_grav` | Peso, rotado a ejes cuerpo: `C @ [0,0,m*g]` | 02 |
| `F_earth` | Coriolis + curvatura terrestre | 06 |
| `F_gear` | Reacción del suelo y fricción | 09 |

Nota sobre `F_grav`: el peso siempre apunta hacia abajo **en NED**. Para
usarlo en ejes cuerpo hay que rotarlo:

```python
F_grav = C @ np.array([0.0, 0.0, m * g])
```

Cuando el avión está invertido, esa multiplicación produce automáticamente un
peso que apunta hacia el techo de la cabina. No hay que programar ningún caso
especial: la matriz de rotación se ocupa.

Y los momentos:

```python
M_total = np.array([L_m, M_m, N_m]) + M_gyro + M_gear
```

---

## 5.4 Integración numérica: por qué RK4

Tenemos $\dot{\mathbf{y}} = \mathbf{f}(\mathbf{y}, t)$ y queremos avanzar en el
tiempo.

### Euler explícito (el que no se usa)

$$\mathbf{y}_{n+1} = \mathbf{y}_n + h\,\mathbf{f}(\mathbf{y}_n)$$

Error local $O(h^2)$, global $O(h)$. Simple y **malo**: para un oscilador,
Euler explícito *añade* energía en cada paso. Un fugoide simulado con Euler
crecería hasta el infinito.

### Runge-Kutta de cuarto orden

$$\begin{aligned}
k_1 &= \mathbf{f}(\mathbf{y}_n)\\
k_2 &= \mathbf{f}(\mathbf{y}_n + \tfrac h2 k_1)\\
k_3 &= \mathbf{f}(\mathbf{y}_n + \tfrac h2 k_2)\\
k_4 &= \mathbf{f}(\mathbf{y}_n + h\,k_3)\\
\mathbf{y}_{n+1} &= \mathbf{y}_n + \tfrac h6\left(k_1 + 2k_2 + 2k_3 + k_4\right)
\end{aligned}$$

Error global $O(h^4)$. Cuesta cuatro evaluaciones por paso, pero **reducir el
paso a la mitad reduce el error dieciséis veces**. Es enormemente más
eficiente que reducir el paso con Euler.

```python
k1 = f(y0, record=True)
y1 = tuple(y0[i] + 0.5*dt*k1[i] for i in range(4))
k2 = f(y1)
y2 = tuple(y0[i] + 0.5*dt*k2[i] for i in range(4))
k3 = f(y2)
y3 = tuple(y0[i] + dt*k3[i] for i in range(4))
k4 = f(y3)
new = tuple(y0[i] + (dt/6.0)*(k1[i] + 2*k2[i] + 2*k3[i] + k4[i])
            for i in range(4))
```

### La prueba de que funciona

El simulador incluye un test que apaga el motor y pone la densidad del aire a
cero. En esas condiciones sólo actúa la gravedad, y la energía específica

$$e = \tfrac12 v^2 + g h$$

**debe conservarse exactamente**. Cualquier deriva es error del integrador:

```
10. Conservacion de energia (motor y aire apagados)
  [OK] energia conservada mejor que 0.5%  ->  deriva max=0.0861 %
```

**0,086 % en 30 segundos.** Ese número es el certificado de calidad del
integrador. Con Euler explícito y el mismo paso, la deriva sería de varios por
ciento y siempre en el mismo sentido.

---

## 5.5 Paso fijo: la decisión más importante del bucle

La física corre a **240 Hz** pase lo que pase con los fotogramas.

```python
PHYS_HZ = 240.0
PHYS_DT = 1.0 / PHYS_HZ

def physics(self, dt):
    steps = int(dt / PHYS_DT) + 1
    steps = min(steps, 12)          # nunca bloquear el bucle
    h = dt / steps
    for _ in range(steps):
        ...
```

### Por qué no se usa el tiempo de fotograma directamente

Si el ordenador se atasca un momento y el fotograma dura 100 ms, integrar un
solo paso de 100 ms sería catastrófico. Razones:

**1. Estabilidad numérica.** El modo de periodo corto tiene ω ≈ 2,3 rad/s,
pero la razón de alabeo llega a 250 °/s = 4,4 rad/s, y los actuadores del FBW
tienen constantes de tiempo de ~0,15 s. El criterio práctico es al menos 10-20
pasos por constante de tiempo más rápida. A 240 Hz hay 36 pasos por cada 0,15
s: cómodo. A 10 Hz habría 1,5: inestable.

**2. Reproducibilidad.** Con paso fijo, la misma entrada da exactamente la
misma trayectoria en cualquier ordenador. Con paso variable, no. Eso hace
imposible depurar y hace que los tests sean inútiles.

**3. Justicia.** Un jugador con mejor ordenador no debe tener un avión
distinto.

El tope de 12 subpasos evita la **espiral de la muerte**: si el sistema va tan
lento que no puede completar los subpasos, intentar recuperar el retraso lo
haría ir aún más lento. Mejor aceptar que el tiempo simulado se retrase un
poco.

---

## 5.6 Saturaciones de seguridad

```python
self.quat  = quat_normalize(self.quat)
self.omega = np.clip(self.omega, -12.0, 12.0)
self.vel   = np.clip(self.vel, -900.0, 900.0)
```

Estos límites **nunca deberían activarse** en vuelo normal: 12 rad/s son 690
°/s, tres veces la razón de alabeo máxima. Están para que un caso patológico
—una colisión rarísima, un valor absurdo del suelo— degrade el simulador en
vez de propagar `NaN` por todo el estado y dejar la pantalla en blanco.

Es defensa en profundidad, no física. Se documenta como tal para que nadie la
confunda con un límite real del avión.

---

## 5.7 El orden dentro de un paso

El orden importa. En [`core/dynamics.cpp`](../raylib/src/core/dynamics.cpp) `step()`:

```
1. Leer atmósfera y estado previo (V, Mach)
2. Actualizar VIENTO            <- fuera del RK4
3. Actualizar MOTOR y TÉRMICA   <- fuera del RK4
4. Consumir combustible
5. Actualizar TOBERAS           <- fuera del RK4
6. Integrar RK4 (4 evaluaciones de las fuerzas)
7. Renormalizar cuaternión, saturar
8. Calcular telemetría derivada
```

### Por qué el viento y el motor están fuera del RK4

Porque **no son parte del estado dinámico**: son entradas externas y estados
internos con dinámica mucho más lenta.

- El viento es un proceso estocástico. Evaluarlo 4 veces con ruido distinto
  dentro de un mismo paso rompería la coherencia del método RK4 (que asume que
  f es una función determinista del estado).
- El motor tiene constante de tiempo 2,6 s. A 240 Hz apenas cambia entre
  subpasos. Integrarlo aparte con Euler es perfectamente adecuado y ahorra
  cuatro evaluaciones.

Esta separación entre "estados rápidos que exigen RK4" y "estados lentos que
se integran aparte" se llama **integración multitasa** y es práctica estándar
en simulación de vuelo real.

---

## 5.8 El truco de `record`

`derivatives()` se llama cuatro veces por paso, con estados distintos. Para la
telemetría sólo interesa la **primera** (la del estado real, no las etapas
intermedias del RK4):

```python
k1 = f(y0, record=True)   # ← sólo esta graba
k2 = f(y1)
k3 = f(y2)
k4 = f(y3)
```

Si se grabara en las cuatro, el panel mostraría los valores de la etapa `k4`,
que corresponde a un estado hipotético a `t + dt`. Sería *casi* correcto y por
eso mismo muy difícil de detectar. Con `record=True` sólo en `k1`, lo que ves
en pantalla es exactamente el estado en que está el avión.

---

## 5.9 El tren de aterrizaje: sistema muelle-amortiguador

El contacto con el suelo se modela con tres puntos (morro y dos principales).
Cada uno es un muelle con amortiguador:

$$F_N = k\,\delta - c\,\dot\delta$$

con δ la penetración en el suelo. Valores del simulador: k = 5,2×10⁵ N/m,
c = 6,5×10⁴ N·s/m.

**Comprobación de reposo:** con 28 000 kg repartidos, la penetración de
equilibrio es

$$\delta = \frac{mg}{k} = \frac{275\,000}{5{,}2\times10^5} = 0{,}53\ \text{m}$$

Medio metro de compresión total del tren: razonable para un caza.

Y el amortiguamiento relativo:

$$\zeta = \frac{c}{2\sqrt{km}} = \frac{65\,000}{2\sqrt{5{,}2\times10^5 \times 28\,000}} = 0{,}27$$

Subamortiguado: el avión rebota un poco al aterrizar, como debe ser.

### La velocidad del punto de contacto

Un detalle que se olvida a menudo: cada pata no se mueve con la velocidad del
CG, sino con

$$\mathbf{v}_{punto} = \mathbf{v}_{cg} + \boldsymbol\omega\times\mathbf{r}$$

```python
v_pt = Ct @ (vel + np.cross(omega, cp_eff))
```

Sin el término $\boldsymbol\omega\times\mathbf{r}$, el avión podría cabecear
libremente sobre sus ruedas sin que el tren se opusiera, y la rotación en el
despegue sería físicamente absurda.

### Fricción

$$F_{fric} = -\mu\,F_N\,\hat{\mathbf{v}}_{horiz}$$

| Situación | μ |
|-----------|---|
| Rodadura libre | 0,03 |
| Frenado máximo | 0,55 |
| Fuera de pista | +0,09 extra |

Más una fuerza lateral que resiste el deslizamiento de costado (las ruedas
guían):

```python
F_fric_ned -= side_dir * clamp(v_side * 900.0, -0.8*Fn, 0.8*Fn)
```

Saturada a 0,8·Fn: un neumático no puede generar fuerza lateral infinita.
Superado ese límite, derrapa. Que es exactamente lo que pasa en la realidad.

---

## 5.10 Verificación: la batería de tests

El simulador incluye [`tests/physics_tests.cpp`](../raylib/tests/physics_tests.cpp) con once grupos de pruebas.
No comprueban que el modelo sea el Su-57 real (imposible, no hay datos
públicos); comprueban que **hace lo que la física obliga**:

```
1.  Vuelo estabilizado            nz=1.001, L=271 kN frente a W=273 kN
2.  Viraje nivelado a 60°         n=2.01 vs 1/cos(60°)=2.01
                                  R=6140 m vs v²/(g·tan φ)=6182 m
3.  Entrada en pérdida            alfa supera el ángulo crítico, cae
4.  Limitador de alfa             pico 26.0° < límite 28°
5.  Limitador de G                pico 8.75 g < 9 g estructural
6.  Reposo en cubierta            no se hunde, el tren aguanta el peso
7.  Conservación de energía       deriva 0.086 % en 30 s
8.  Robustez numérica             mandos agresivos: sin NaN, |q| = 1
9.  Prestaciones                  Mach 1.70 horizontal a 11 km; 13.5 kg/s
10. Despegue desde la cubierta    rota a 140 kt y sube
11. El agua es sólida             el avión se detiene en la superficie
```

**El test 2 es el más valioso.** Compara el resultado de integrar las
ecuaciones completas contra dos identidades analíticas exactas del viraje
nivelado. Que coincidan hasta el 1 % significa que el reparto de fuerzas, las
rotaciones, el integrador y la ley de control están todos bien a la vez.

Ejecútalos:

```bash
./compilar.sh pruebas
```

---

**Anterior:** [Volumen 04 — Momentos y estabilidad](vol-04-momentos-y-estabilidad.md)
**Siguiente:** [Volumen 06 — Centrípeta, centrífuga, Coriolis y G](vol-06-fuerzas-ficticias.md)
