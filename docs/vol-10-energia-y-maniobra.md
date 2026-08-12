# Volumen 10 — Energía y maniobra

> "La velocidad es vida" es la frase más repetida de la aviación de combate.
> Es incompleta. La correcta es: **la energía es vida**, y la velocidad sólo
> es una de sus dos formas.

---

## 10.1 Altura de energía

Un avión tiene energía cinética y potencial:

$$E = \tfrac12 m v^2 + m g h$$

Dividiendo por el peso $mg$ se obtiene una magnitud con unidades de longitud:

$$\boxed{\ H_e = h + \frac{v^2}{2g}\ }$$

La **altura de energía**. Se interpreta así: es la altitud a la que llegaría el
avión si convirtiera *toda* su velocidad en altura, sin pérdidas.

### Por qué es tan útil

Porque **altura y velocidad son intercambiables**, casi sin coste. Un avión
puede convertir una en otra tirando o empujando la palanca. Lo que no puede es
crear energía de la nada.

Ejemplos con el Su-57:

| Estado | h | v | v²/2g | H_e |
|--------|---|---|-------|-----|
| A | 3 000 m | 250 m/s | 3 186 m | **6 186 m** |
| B | 6 000 m | 100 m/s | 510 m | 6 510 m |
| C | 1 000 m | 320 m/s | 5 220 m | **6 220 m** |

Los estados A y C tienen prácticamente la misma energía. **Son equivalentes**:
desde A puedes llegar a C picando, y desde C a A tirando. El estado B tiene
algo más de energía pero está en una posición peligrosa (lento y alto: poca
maniobrabilidad).

---

## 10.2 Potencia específica en exceso (Ps)

$H_e$ dice cuánta energía tienes. $P_s$ dice a qué ritmo la cambias:

$$\boxed{\ P_s = \frac{dH_e}{dt} = \frac{V(T - D)}{W}\ }$$

Unidades: metros por segundo. Es "cuántos metros de altura de energía ganas
por segundo".

**Interpretación directa:**

- $P_s > 0$: puedes subir **o** acelerar. No las dos gratis.
- $P_s = 0$: estás en tu límite. Cualquier cosa que hagas te cuesta energía.
- $P_s < 0$: **estás perdiendo energía.** Aunque vayas rápido ahora, no dura.

```python
t.energy_height = t.altitude + t.tas**2 / (2.0 * G0)
if t.weight > 1.0:
    t.ps = t.tas * (t.thrust - t.drag) / t.weight
```

### El cálculo que hay que entender

Un viraje sostenido a 9 G:

- $C_L$ se multiplica por 9
- La resistencia inducida va con $C_L^2$: se multiplica por **81**
- La resistencia total se multiplica por ~5-8 según el punto de vuelo

Con T = 294 kN y una resistencia que pasa de 47 kN a ~280 kN, a 250 m/s:

$$P_s = \frac{250 \times (294\,000 - 280\,000)}{275\,000} = 12{,}7\ \text{m/s}$$

Apenas positivo. Y si el motor no está en postcombustión (T = 176 kN):

$$P_s = \frac{250 \times (176\,000 - 280\,000)}{275\,000} = -94\ \text{m/s}$$

**Pierde 94 metros de altura de energía por segundo.** En 30 segundos de
viraje máximo se ha comido casi 3 000 metros de energía. Ha pasado de ser
rápido y alto a ser lento y bajo.

**Esta es la razón real de que en combate aéreo no se vire a máximo continuamente.**
No es una cuestión de estilo: es aritmética. El que gasta su energía queda
indefenso.

---

## 10.3 Las dos velocidades de viraje

### Viraje instantáneo

Lo más rápido que puedes girar **ahora mismo**, sin importar lo que cueste:

$$\dot\psi_{inst} = \frac{g\sqrt{n^2-1}}{V}$$

Limitado por lo que sea menor: el $C_{L,max}$ del ala o el límite estructural.

### Viraje sostenido

Lo más rápido que puedes girar **manteniendo la energía** ($P_s = 0$). Aquí
manda el empuje: hay que producir la sustentación sin que la resistencia
supere al empuje.

$$\dot\psi_{sost}: \quad T = D(n)$$

**Ejemplo:** un avión puede virar instantáneamente a 25 °/s, pero
sostenidamente sólo a 15 °/s. Los primeros segundos gira a 25 y luego se
desacelera hasta que sólo puede 15.

En combate real esto define dos estrategias:
- **Viraje instantáneo:** ganar puntería rápido, aceptando quedarse sin energía.
- **Viraje sostenido:** girar más despacio pero mantener la energía.

---

## 10.4 La velocidad de esquina

Las dos limitaciones —aerodinámica y estructural— se cruzan en un punto:

$$V_{esquina} = \sqrt{\frac{2\,n_{max}\,W}{\rho\,S\,C_{L,max}}}$$

Para el Su-57 a nivel del mar (n = 9, W = 275 kN, $C_{L,max} \approx 1{,}6$):

$$V_{esquina} = \sqrt{\frac{2 \times 9 \times 275\,000}{1{,}225 \times 78{,}8 \times 1{,}6}} = 180\ \text{m/s} = 350\ \text{kt}$$

**A esa velocidad exacta el avión gira más rápido que a cualquier otra.**

- **Más despacio:** el ala no puede dar 9 G. Entras en pérdida antes.
- **Más rápido:** la estructura no aguanta más de 9 G, y $\dot\psi = g\sqrt{n^2-1}/V$
  decrece con V.

Velocidad de giro en la esquina:

$$\dot\psi = \frac{9{,}81\sqrt{81-1}}{180} = 0{,}487\ \text{rad/s} = 27{,}9\ \text{°/s}$$

Un giro completo en **12,9 segundos**.

> **La velocidad de esquina es el dato táctico más importante de un caza.** Un
> piloto de combate la conoce de memoria para su avión y a cada altitud.

---

## 10.5 El diagrama V-n

Poniendo el factor de carga frente a la velocidad se obtiene la envolvente de
maniobra:

```
  n
  |
+9|. . . . . . ┌──────────────────────┐ ← límite estructural (+9 g)
  |          ╱ │                      │
  |        ╱   │                      │
  |      ╱     │                      │
+1|────╱───────┼──────────────────────┤
  |  ╱         │                      │
 0|╱           │                      │
  |            │                      │  ← límite de presión dinámica
-3|. . . . ╲───┴──────────────────────┘     (q̄ máx)
  |         ╲
  +---------+--+----------------------+--> V
        V_pérdida  V_esquina        V_max
     (curva CL_max)
```

- **Curva izquierda:** límite aerodinámico, $n = \frac{\bar q S C_{L,max}}{W}$.
  Es una parábola en V. Por debajo, pérdida.
- **Techo plano:** límite estructural, +9 g. La estructura se rompe.
- **Suelo:** −3 g. Asimétrico por la fisiología y por el diseño estructural.
- **Pared derecha:** límite de presión dinámica (78 kPa en el simulador).
  Por encima, las cargas de flexión y el *flutter* rompen el avión.

El simulador vigila los tres límites:

```python
t.over_g = t.nz > CFG.n_limit_pos or t.nz < CFG.n_limit_neg
t.over_q = t.qbar > CFG.q_limit
```

Y los declara accidente si se superan con margen:

```python
elif t.nz > 13.0 or t.nz < -6.0:
    self._crash("Rotura estructural por factor de carga")
elif t.qbar > CFG.q_limit * 1.45:
    self._crash("Rotura por presion dinamica")
```

> Los factores 13 g y 1,45·q̄ no son arbitrarios: reflejan el **factor de
> seguridad** de diseño aeronáutico. Se diseña para un límite operativo (9 g)
> y una carga última (~1,5×) que la estructura aguanta una vez sin romperse,
> aunque quede dañada.

---

## 10.6 Maniobras clásicas, explicadas con energía

### Yo-yo alto

Estás girando detrás de un adversario pero te pasas de rápido. Subes: conviertes
velocidad en altura ($H_e$ constante), giras más cerrado arriba porque vas más
lento, y vuelves a bajar recuperando la velocidad.

**Balance energético: prácticamente nulo.** Sólo has reorganizado dónde tienes
la energía. Es maniobra gratis.

### Yo-yo bajo

El contrario: picas para acelerar, cortas camino y vuelves a subir.

### Immelmann

Medio loop hacia arriba + medio tonel. Cambias 180° de rumbo y ganas altura, a
cambio de perder mucha velocidad.

$$\Delta h \approx \frac{v_1^2 - v_2^2}{2g}$$

### Split-S

El inverso: medio tonel + medio loop hacia abajo. Cambias 180° de rumbo y ganas
velocidad, gastando altura. **Peligroso cerca del suelo:** hace falta suficiente
altura o el medio loop te lleva contra el terreno.

### La cobra de Pugachov

El avión levanta el morro más de 90° manteniendo la trayectoria, se convierte
en una pared frente al viento, frena brutalmente y vuelve a bajar el morro.

**Requiere tres cosas simultáneas** que el simulador modela todas:

1. **Sustentación de vórtice** para mantener control aerodinámico a α altísimo
   (Volumen 03 § 3.4).
2. **Empuje vectorial** para bajar el morro cuando las superficies ya no
   muerden (Volumen 04 § 4.6).
3. **Un limitador de α que se pueda desactivar** — tecla `X`, modo
   supermaniobra, que sube el límite de 28° a 40°.

Energéticamente es **desastrosa**: pierde casi toda la velocidad. En combate
real sirve para hacer que un perseguidor te sobrepase. Su valor es más
demostrativo que táctico.

---

## 10.7 Techo de vuelo

El techo es donde $P_s = 0$ con el motor a tope: el punto en que el empuje
disponible iguala exactamente a la resistencia mínima.

Dos efectos empujan en la misma dirección al subir:

1. El **empuje cae** con la densidad (Volumen 07): a 15 km queda el 21 %.
2. La **resistencia sube**, porque hace falta más $C_L$ para sustentar con
   menos $\bar q$, y la resistencia inducida va con $C_L^2$.

El punto donde las dos curvas se cortan es el techo. Por encima, el avión
simplemente no puede mantenerse.

Existe además el **techo de combate**, definido como la altura donde
$P_s = 2{,}5$ m/s (aún puedes subir a 500 ft/min). Es el techo operativamente
útil, y suele estar 1-2 km por debajo del techo absoluto.

---

## 10.8 Qué mirar en el simulador

Página **3 ENERGIA**:

```
02 ENERGIA
   ALTURA DE ENERGIA  He     23043 ft
   POT. ESPECIFICA  Ps      +19864 fpm    ← verde: ganas energía
   ENERGIA CINETICA        1091.16 MJ
   ENERGIA POTENCIAL        796.37 MJ
   TOTAL                   1887.53 MJ

03 VIRAJE: CENTRIPETA vs CENTRIFUGA
   RADIO DE VIRAJE  R         5868 m
   VELOCIDAD DE GIRO          2.83 gr/s
   ALABEO PARA ESTE GIRO      55.6 gr
   ACELERACION CENTRIPETA     1.46 g
```

### Experimento 1 — El intercambio energético

1. Vuela estabilizado y anota `ALTURA DE ENERGIA`.
2. Corta el gas a cero.
3. Tira suavemente hasta subir 1 000 m.
4. Mira `ALTURA DE ENERGIA` otra vez.

Habrá bajado sólo un poco (lo que se ha comido la resistencia), no los 1 000 m
que has subido. **La altura que ganaste la pagaste con velocidad, no con
energía.**

### Experimento 2 — El coste de virar

1. Vuela estabilizado a Mach 0,8 con gas militar. Anota `Ps`.
2. Mete 9 G de viraje.
3. Mira `Ps` volverse rojo y muy negativo.
4. Mira la velocidad caer.

Estás viendo, en directo, por qué el combate aéreo es una guerra por la energía.

### Experimento 3 — Buscar la velocidad de esquina

1. Vuela a 350 kt CAS a baja cota.
2. Tira a fondo y cronometra un giro de 360° usando el rumbo del HUD.
3. Repite a 250 kt y a 500 kt.

Verás que a 350 kt el giro es más rápido que en los otros dos casos. Acabas de
medir experimentalmente la velocidad de esquina de tu avión.

---

**Anterior:** [Volumen 09 — Entorno](vol-09-entorno.md)
**Siguiente:** [Volumen 11 — Cómo se dibuja el mundo](vol-11-render-3d.md)
