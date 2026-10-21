# Volumen 06 — Centrípeta, centrífuga, Coriolis y G

> Este es el volumen que pediste. También es donde más se equivoca la
> divulgación. La frase "la fuerza centrífuga no existe" es correcta pero
> incompleta, y la incompletitud es justo lo interesante.

---

## 6.1 El origen de todo: marcos inerciales

La segunda ley de Newton, $\sum\mathbf{F} = m\mathbf{a}$, **sólo vale en un
marco inercial** (uno que no acelera ni gira).

Si insistes en escribir las ecuaciones en un marco que gira —y en un avión no
tienes más remedio, porque el avión gira— la ley deja de cumplirse... a menos
que añadas unos términos correctores.

Esos términos correctores son las **fuerzas ficticias** (también llamadas
inerciales o aparentes). No son interacciones: nadie las ejerce. Son el precio
matemático de trabajar en un marco no inercial.

La relación general entre la aceleración medida en un marco inercial y la
medida en un marco que gira con velocidad angular **ω** es:

$$\mathbf{a}_{in} = \mathbf{a}_{rot} + \underbrace{2\boldsymbol\omega\times\mathbf{v}_{rot}}_{\text{Coriolis}} + \underbrace{\boldsymbol\omega\times(\boldsymbol\omega\times\mathbf{r})}_{\text{centrífuga}} + \underbrace{\dot{\boldsymbol\omega}\times\mathbf{r}}_{\text{Euler}}$$

Despejando $\mathbf{a}_{rot}$ y multiplicando por m, cada término pasa al lado
de las fuerzas con signo cambiado. Ahí nacen la centrífuga y la de Coriolis.

---

## 6.2 Centrípeta: la fuerza real

**La fuerza centrípeta es una fuerza real**, y no es un tipo de fuerza: es un
**papel** que desempeña cualquier fuerza real.

Definición: es la componente de la fuerza neta **perpendicular a la velocidad**.
Es la única que puede curvar una trayectoria, porque una fuerza paralela a la
velocidad sólo cambia el módulo.

$$\boxed{\ F_c = \frac{m v^2}{R} \qquad a_c = \frac{v^2}{R}\ }$$

En un avión, la fuerza centrípeta la proporciona **la sustentación inclinada**.
Y ese es el mecanismo entero del viraje:

```
Vuelo recto:              Viraje con alabeo φ:

      L                          L
      ↑                         ↗
      |                        /
   ───┼───                 ───╱───
      |                      /  ↘ componente horizontal = CENTRÍPETA
      ↓ W                     ↓ W
```

Al alabear un ángulo φ, la sustentación se descompone:

- Componente vertical: $L\cos\phi$ — debe seguir soportando el peso
- Componente horizontal: $L\sin\phi$ — **es la fuerza centrípeta**

### Las dos ecuaciones del viraje nivelado

**Vertical** (para no perder altura): $L\cos\phi = W$

$$\boxed{\ n = \frac{L}{W} = \frac{1}{\cos\phi}\ }$$

**Horizontal** (la centrípeta): $L\sin\phi = \dfrac{mv^2}{R}$

Dividiendo la segunda entre la primera:

$$\tan\phi = \frac{v^2}{gR} \quad\Longrightarrow\quad \boxed{\ R = \frac{v^2}{g\tan\phi}\ }$$

Y la velocidad angular de giro:

$$\omega_{giro} = \frac{v}{R} = \frac{g\tan\phi}{v}$$

### Tabla que conviene memorizar

| Alabeo φ | n = 1/cos φ | Peso aparente de un piloto de 80 kg |
|----------|-------------|--------------------------------------|
| 0° | 1,00 | 80 kg |
| 30° | 1,15 | 92 kg |
| 45° | 1,41 | 113 kg |
| **60°** | **2,00** | **160 kg** |
| 75° | 3,86 | 309 kg |
| 80° | 5,76 | 461 kg |
| 84° | 9,57 | 766 kg ← límite estructural |

**Lectura clave:** los primeros 45° de alabeo casi no cuestan G. Los últimos
10 son brutales. Y para virar a 90° de alabeo haría falta *n* infinito: por eso
un avión con las alas verticales **no vira, cae**.

### Verificación numérica en el simulador

El [test 2](../raylib/tests/physics_tests.cpp) hace exactamente esto: alabea a 60°, deja que
se estabilice y compara contra las fórmulas:

```
2. Viraje nivelado y relacion centripeta
  [OK] mantiene 60 gr de alabeo         -> alabeo=60.2 gr
  [OK] hay fuerza centripeta            -> Fc=461 kN
  [OK] n concuerda con 1/cos(alabeo)    -> nz=2.01  teorico=2.01
  [OK] R concuerda con v^2/(g tan phi)  -> R=6140  teorico=6182
  [OK] viraje coordinado                -> beta=-0.00 gr
  [OK] altitud casi mantenida           -> vs=-1.9 m/s
```

**nz = 2,01 frente a 2,01 teórico.** El simulador no impone esa relación en
ningún sitio: emerge de integrar Newton-Euler con la aerodinámica completa.
Que salga exacta es la mejor prueba de que todo está bien.

### Cómo lo calcula el simulador

No usa la fórmula. Extrae la componente perpendicular de la fuerza neta real:

→ [`core/dynamics.cpp`](../raylib/src/core/dynamics.cpp) `_post()`

```python
Fh = t.F_net_ned.copy()
Fh[2] = 0.0                          # sólo la parte horizontal
vh = np.array([vel_ned[0], vel_ned[1], 0.0])
vhat = vh / np.linalg.norm(vh)
# Sólo la parte PERPENDICULAR a la velocidad curva la trayectoria
F_perp = Fh - vhat * float(Fh @ vhat)
t.centripetal = float(np.linalg.norm(F_perp))
a_c = t.centripetal / t.mass
t.turn_radius = vh_n * vh_n / a_c
t.turn_rate = a_c / vh_n
```

La línea `F_perp = Fh - vhat*(Fh·vhat)` es la **proyección ortogonal**: quita
de la fuerza horizontal la parte paralela a la velocidad (que acelera o frena)
y deja la parte perpendicular (que curva). Es la definición de centrípeta,
implementada literalmente.

---

## 6.3 Centrífuga: la fuerza que no existe (y por qué la sientes)

Si vas en el avión y sientes que algo te aplasta contra el asiento en un
viraje, ¿qué es?

**Nada.** Nadie te empuja hacia afuera. Lo que ocurre es:

1. Tu cuerpo, por inercia, quiere seguir recto (primera ley de Newton).
2. El asiento te empuja hacia **adentro** de la curva.
3. Tú percibes la presión del asiento sobre tu espalda.

La sensación es de ser empujado hacia afuera, pero la única fuerza real es la
del asiento empujándote hacia adentro. **Lo que sientes es tu propia inercia
resistiéndose a ser curvada.**

### Entonces ¿por qué se usa el término?

Porque en el marco de referencia del avión —que gira— las ecuaciones sólo
funcionan si añades un término $-m\boldsymbol\omega\times(\boldsymbol\omega
\times\mathbf{r})$. Y ese término se comporta *exactamente* como una fuerza
real dirigida hacia afuera. Para un pasajero que hace física dentro del avión,
es indistinguible de una fuerza.

**Ambas descripciones son correctas.** La diferencia está sólo en desde dónde
miras:

| Desde fuera (marco inercial) | Desde dentro (marco del avión) |
|------------------------------|--------------------------------|
| Hay una fuerza centrípeta que curva la trayectoria | Hay una fuerza centrífuga que se equilibra con la centrípeta |
| El pasajero acelera hacia el centro | El pasajero está en equilibrio |
| No existe la centrífuga | La centrífuga es tan real como cualquier otra |

### Dónde aparece en el código

En la ecuación de traslación, escrita en ejes cuerpo:

```python
acc = F_total / m - np.cross(omega, vel)
#                   ^^^^^^^^^^^^^^^^^^^^
#                   este término ES la centrífuga/centrípeta
```

`-ω × v` no está calculado como una fuerza: es el término que aparece al
derivar un vector en un marco rotante. Está en el lado de la aceleración, no
en el de las fuerzas. Esa colocación es la afirmación matemática de que "no es
una fuerza".

---

## 6.4 Factor de carga: lo que realmente sientes

El **factor de carga** es la fuerza específica (fuerza por unidad de masa)
medida por un acelerómetro solidario al avión, dividida por g:

$$n_z = \frac{(\mathbf{F}_{aero} + \mathbf{F}_{prop} + \mathbf{F}_{suelo})_z}{-m g_0}$$

**La gravedad NO aparece en la fórmula.** Esto es fundamental y es la
manifestación del **principio de equivalencia** de Einstein:

> Un acelerómetro no puede distinguir entre aceleración y gravedad. En caída
> libre marca cero, aunque la gravedad esté actuando plenamente.

Por eso:

| Situación | nz | Qué siente el piloto |
|-----------|-----|----------------------|
| Vuelo recto y nivelado | +1,0 | Peso normal |
| Caída libre / parábola | 0,0 | Ingravidez (así entrenan los astronautas) |
| Viraje a 60° | +2,0 | Doble de peso |
| Tirón máximo | +9,0 | 9× su peso |
| Vuelo invertido nivelado | −1,0 | Colgado de los cinturones |
| Empujón brusco | −3,0 | Sangre hacia la cabeza |

```python
F_spec = (L['F_aero'] + L['F_thrust'] + L['F_gear']) / L['m']
t.nx = F_spec[0] / G0
t.ny = F_spec[1] / G0
t.nz = -F_spec[2] / G0     # signo menos: z cuerpo va hacia abajo
```

**Por qué la asimetría +9 / −3.** La estructura resiste más en un sentido que
en otro (las alas están diseñadas para ser tiradas hacia arriba), pero sobre
todo es el cuerpo humano: con G positiva la sangre se va a los pies y hay
maniobras y trajes anti-G para combatirlo. Con G negativa la sangre se acumula
en la cabeza, los capilares oculares revientan (*red-out*) y no hay
contramedida posible. Por eso −3 g es el límite.

---

## 6.5 Fisiología: G-LOC

A partir de ~5 G sostenidas, el corazón no puede bombear sangre hasta el
cerebro contra la aceleración. La secuencia es siempre la misma:

1. **Velo gris** (~4-5 G): visión periférica se apaga.
2. **Visión en túnel** (~5-6 G): sólo queda un círculo central.
3. **Apagón** (*black-out*, ~6-7 G): visión perdida, consciencia intacta.
4. **G-LOC** (*G-induced Loss Of Consciousness*): inconsciencia. Al recuperar
   hay 15-30 s de confusión total. En combate a baja cota, es mortal.

Detalle crucial: hay unos **5 segundos de reserva** de oxígeno cerebral. Un
tirón brusco de 9 G que dure 2 segundos no causa G-LOC. Uno de 6 G sostenido
15 segundos, sí. **La exposición acumulada importa más que el pico.**

El simulador lo modela como un depósito que se llena y se vacía:

```python
if gz > 4.0:
    self._g_exposure += (gz - 4.0) * dt * 0.30
elif gz < -1.5:
    self._g_exposure += (-gz - 1.5) * dt * 0.55   # G negativa: mucho peor
else:
    self._g_exposure -= dt * 0.55                  # recuperación
```

Y se dibuja como un oscurecimiento circular que se cierra desde los bordes
(→ [`view/hud.cpp`](../raylib/src/view/hud.cpp) `_gloc()`). No es un efecto decorativo: es
literalmente lo que ve el piloto.

**Experimento:** página 3 de la leyenda, `TOLERANCIA A G RESTANTE`. Mantén
7 G durante 10 segundos y observa cómo se cierra la pantalla.

---

## 6.6 Coriolis: la Tierra gira debajo de ti

La Tierra da una vuelta cada 23 h 56 min:

$$\Omega = \frac{2\pi}{86\,164} = 7{,}292\times10^{-5}\ \text{rad/s}$$

Cualquier objeto que se mueva sobre ella sufre la aceleración de Coriolis:

$$\mathbf{a}_{Cor} = -2\,\boldsymbol\Omega\times\mathbf{v}$$

### Magnitud real

Su-57 a 250 m/s en latitud 45°:

$$a_{Cor} \approx 2\,\Omega\,v\,\sin(45°) = 2(7{,}29\times10^{-5})(250)(0{,}707) = 0{,}026\ \text{m/s}^2$$

Eso es **0,26 % de g**. Insignificante instante a instante. Pero es una
aceleración *constante y siempre en el mismo sentido*, así que se integra:

$$\text{desviación} = \tfrac12 a t^2$$

| Tiempo de vuelo | Distancia | Desviación lateral |
|-----------------|-----------|---------------------|
| 1 min | 15 km | 47 m |
| 10 min | 150 km | 4,7 km |
| 1 hora | 900 km | **170 km** |

**170 km de error.** Por eso todo sistema de navegación inercial corrige
Coriolis explícitamente: sin ello, un misil de crucero fallaría por completo.

En el hemisferio norte la desviación es siempre **a la derecha**; en el sur, a
la izquierda. Es el mismo efecto que hace girar los huracanes.

```python
omega_e_ned = OMEGA_EARTH * np.array([cos(lat), 0.0, -sin(lat)])
omega_e_b = C @ omega_e_ned
a_coriolis = -2.0 * np.cross(omega_e_b, vel)
```

> El vector de rotación terrestre en coordenadas NED locales tiene componente
> norte $\Omega\cos(\text{lat})$ y componente vertical $-\Omega\sin(\text{lat})$
> (negativa porque z va hacia abajo). En el ecuador es puramente horizontal; en
> el polo, puramente vertical.

---

## 6.7 El efecto Eötvös: pesas menos volando al este

La Tierra es redonda. Volar horizontalmente sobre una esfera es **moverse en
círculo**, y eso requiere una aceleración centrípeta hacia el centro:

$$a_{transporte} = \frac{v_h^2}{R_T + h}$$

Esa aceleración la aporta la gravedad, así que **queda menos gravedad
disponible para pesarte**. Vuelas y pesas menos.

A 680 m/s (Mach 2):

$$a = \frac{680^2}{6{,}371\times10^6} = 0{,}073\ \text{m/s}^2 = 0{,}74\%\ \text{de }g$$

Casi un 1 % del peso. Para un avión de 28 t son **200 kg menos**.

```python
vh2 = vel_ned[0]**2 + vel_ned[1]**2
a_transport = C @ np.array([0.0, 0.0, -vh2 / (R_EARTH + altitude)])
```

Se llama **efecto Eötvös** y es medible: los gravímetros de prospección
geológica montados en avión tienen que corregirlo. Volar hacia el este (a
favor de la rotación terrestre) reduce el peso aparente; hacia el oeste, lo
aumenta.

Llevado al extremo: si volaras a **7 900 m/s** (velocidad orbital), $v^2/R = g$
y pesarías exactamente cero. Estarías en órbita. **Un satélite no es más que
un avión que vuela lo bastante rápido como para que el efecto Eötvös cancele
la gravedad entera.**

---

## 6.8 Acoplamiento inercial

Volviendo a la ecuación de rotación:

$$\dot{\boldsymbol\omega} = \mathbf{I}^{-1}\left[\mathbf{M} - \boldsymbol\omega\times(\mathbf{I}\boldsymbol\omega)\right]$$

El término $\boldsymbol\omega\times(\mathbf{I}\boldsymbol\omega)$ es nulo sólo
si **ω** es paralelo a un eje principal de inercia. En cualquier otro caso,
girar sobre un eje genera momentos sobre los otros.

**Caso concreto y peligroso:** el avión rola rápido (p grande) mientras tiene
el morro alto (α alto, luego q ≠ 0). Con $I_{zz} \gg I_{xx}$:

$$M_{acoplado,z} \approx p\,q\,(I_{yy} - I_{xx})$$

Con p = 4 rad/s, q = 0,3 rad/s, $(I_{yy}-I_{xx})$ = 151 000:

$$M = 4 \times 0{,}3 \times 151\,000 = 181\ \text{kN·m}$$

Un momento de guiñada enorme que nadie ha pedido. Puede meter el avión en
barrena.

Este fenómeno mató a varios pilotos de pruebas en los años 50 (el X-3 y el
F-100 fueron casos célebres) antes de que se entendiera. La solución moderna:
**el FBW limita la razón de alabeo cuando α es alto**:

```python
p_max = 250.0*D2R * clamp(1.0 - 0.72*abs(state.alpha)/(35*D2R), 0.15, 1.0)
```

A 35° de α la razón de alabeo máxima cae al 15 %: de 250 °/s a 37 °/s.

---

## 6.9 Qué mirar en el simulador

### Página 1 — FUERZAS

```
02 FUERZAS SOBRE EL AVION
   ▮ SUSTENTACION  L      271.9 kN
   ▮ RESISTENCIA   D       47.1 kN
   ▮ EMPUJE        T      158.4 kN
   ▮ PESO          W      272.0 kN
   ▮ CENTRIPETA    Fc      15.6 kN   <- casi cero en vuelo recto
   ▮ RESULTANTE    F      112.7 kN

04 TIERRA EN ROTACION
   FUERZA DE CORIOLIS      695.8 N
   GRAVEDAD LOCAL        9.79745 m/s2
   PESO PERDIDO POR ALTURA 255.5 N
```

Los colores de los cuadraditos coinciden con los vectores dibujados en 3D
alrededor del avión (tecla `H`). Puedes cruzar número y flecha directamente.

### Página 3 — ENERGÍA

```
03 VIRAJE: CENTRIPETA vs CENTRIFUGA
   RADIO DE VIRAJE  R        5868 m
   VELOCIDAD DE GIRO         2.83 gr/s
   ALABEO PARA ESTE GIRO     55.6 gr
   ACELERACION CENTRIPETA    1.46 g
```

**El experimento definitivo:**

1. Cámara en órbita (`C` hasta ORBITA), vectores activos (`H`).
2. Alabea a 60° y estabiliza.
3. Mira el vector **violeta** (centrípeta): apunta al centro del viraje.
4. Comprueba que `ALABEO PARA ESTE GIRO` ≈ tu alabeo real. Si coinciden, el
   viraje es coordinado y nivelado.
5. Comprueba que `nz` (página 1) ≈ 1/cos(60°) = 2,00.

Estás viendo la ecuación del viraje resuelta en tiempo real por un integrador
que no la conoce.

---

**Anterior:** [Volumen 05 — Cuerpo rígido 6DOF](vol-05-cuerpo-rigido-6dof.md)
**Siguiente:** [Volumen 07 — Propulsión y térmica](vol-07-propulsion-y-termica.md)
