# Volumen 09 — Viento, turbulencia y suelo

> El aire nunca está quieto y el suelo siempre está debajo. Dos hechos que
> cambian por completo el despegue y el aterrizaje.

---

## 9.1 La distinción fundamental

**El ala no sabe nada del suelo. Sólo siente aire.**

$$\mathbf{v}_{relativa} = \mathbf{v}_{avión} - \mathbf{v}_{aire}$$

Toda la aerodinámica —sustentación, resistencia, α, β, Mach— se calcula con
$\mathbf{v}_{relativa}$. La velocidad sobre el suelo sólo sirve para navegar.

```python
vel_rel = vel - C @ wind
alpha, beta, V = self._aero_angles(vel_rel)
```

### La consecuencia que mata

Un avión aterrizando con 20 m/s de viento en cara vuela a 60 m/s respecto al
aire pero se acerca al suelo a 40 m/s. Si el viento **cesa de golpe** (cizalladura),
su velocidad respecto al aire cae instantáneamente a 40 m/s. La sustentación,
que va con V², cae un **56 %**.

El avión se desploma. Ha habido accidentes graves por exactamente esto (Delta
191 en 1985, Dallas). Es la razón de que los aeropuertos tengan detectores de
cizalladura.

---

## 9.2 Viento medio: el perfil logarítmico

El viento no es uniforme con la altura. La fricción con el suelo lo frena, y
esa frenada se propaga hacia arriba formando la **capa límite atmosférica**.

$$V(h) = V_{ref}\,\frac{\ln(h/z_0)}{\ln(h_{ref}/z_0)}$$

donde $z_0$ es la **longitud de rugosidad**: cuánto frena el terreno.

| Terreno | z₀ (m) |
|---------|--------|
| Mar en calma | 0,0002 |
| Pista de aeropuerto | 0,01 – 0,05 |
| Campo abierto | 0,03 – 0,10 |
| Bosque | 0,5 – 1,0 |
| Ciudad | 1,0 – 3,0 |

El simulador usa z₀ = 0,15 m.

**Ejemplo con 6 m/s a 10 m de altura:**

| Altura | Viento (m/s) |
|--------|--------------|
| 10 m | 6,0 |
| 50 m | 8,3 |
| 200 m | 10,4 |
| 1 000 m | 13,0 |
| 3 000 m | 18,7 (con el término de gradiente de presión) |

**El viento se triplica entre la pista y 3 000 m.** Por eso la deriva que se
ve en el HUD del simulador crece al subir.

```python
prof = math.log(h / self.roughness) / math.log(10.0 / self.roughness)
prof *= 1.0 + 0.00012 * h      # en altura acelera por gradiente de presión
speed = self.speed_10m * prof
```

---

## 9.3 La espiral de Ekman: el viento gira con la altura

Cerca del suelo, la fricción frena el viento y rompe el equilibrio entre la
fuerza de Coriolis y el gradiente de presión. El resultado es que **la
dirección del viento cambia con la altura**, girando hacia la derecha en el
hemisferio norte (hasta ~30°).

```python
veer = math.radians(28.0) * (1.0 - math.exp(-h / 900.0))
d = self.direction + veer
```

Es un efecto real y bien conocido por los pilotos: el viento en pista y el
viento a 500 m no soplan en la misma dirección.

### Convenio meteorológico

Cuidado con esto, es fuente constante de errores: **"viento de 250°" significa
que sopla DESDE 250°**, es decir, hacia 70°.

```python
vx = -speed * math.cos(d)   # componente Norte
vy = -speed * math.sin(d)   # componente Este
```

Los signos negativos son ese convenio.

---

## 9.4 Turbulencia: el modelo de Dryden

La turbulencia no es ruido blanco: tiene **estructura y memoria**. Una ráfaga
tarda un tiempo en pasar; el aire está correlacionado espacialmente.

El modelo de **Dryden** (norma MIL-F-8785C) representa la turbulencia como
ruido blanco filtrado por un pasa-bajos cuya constante de tiempo depende de la
escala de las ráfagas y de la velocidad del avión:

$$\tau = \frac{L}{V}$$

donde L es la **escala de longitud** de la turbulencia. Físicamente: cuánto
mide una ráfaga. El avión la cruza en τ segundos.

$$L_w = \frac{h}{(0{,}177 + 0{,}000823h)^{1{,}2}} \quad (h < 600\ \text{m}), \qquad L = 200\ \text{m} \ (h > 600\ \text{m})$$

```python
L = 200.0 if h > 600.0 else h / (0.177 + 0.000823*h)**1.2
L = min(max(L, 30.0), 750.0)

sigma = self.turbulence * 3.2 * math.exp(-h / 4500.0)
sigma += self.turbulence * 0.6      # turbulencia de aire claro residual

tau = L / max(tas, 20.0)
alpha = math.exp(-dt / tau)
gain = sigma * math.sqrt(1.0 - alpha*alpha)
for i in range(3):
    self._gust[i] = alpha*self._gust[i] + gain*self.rng.gauss(0.0, 1.0)
```

### Por qué la ganancia es √(1−α²)

Para que el filtro produzca una señal con desviación típica exactamente σ.
Si el estado es $x_{n+1} = \alpha x_n + g\,w_n$ con $w$ ruido unitario, en
régimen estacionario:

$$\sigma_x^2 = \alpha^2\sigma_x^2 + g^2 \quad\Longrightarrow\quad g = \sigma_x\sqrt{1-\alpha^2}$$

Sin esta corrección, la intensidad de la turbulencia dependería del paso de
integración: a 240 Hz sería distinta que a 60 Hz. Con ella, es independiente.
**Es la diferencia entre un modelo estocástico correcto y uno que sólo
funciona con un dt concreto.**

### Dependencia con la altura

$\sigma \propto e^{-h/4500}$: la turbulencia nace del suelo (calentamiento,
obstáculos) y se atenúa al subir. Se le suma un término constante que
representa la **turbulencia de aire claro**, que puede aparecer a cualquier
altura cerca de corrientes en chorro.

---

## 9.5 Térmicas

Sobre terreno calentado por el sol se forman columnas de aire ascendente. El
simulador las modela como celdas gaussianas:

```python
for cn, ce, radius, k in self.cells:
    d2 = (north-cn)**2 + (east-ce)**2
    if d2 < 9.0*r2:
        w += k * self.strength * math.exp(-d2 / r2)
return w * max(0.0, 1.0 - altitude/3500.0)
```

Ascendencias de varios m/s. Un planeador vive de ellas; para un caza son un
bache. El factor final las apaga al acercarse a la base de las nubes (3 500 m
en el modelo), que es donde el aire ascendente se condensa y pierde flotabilidad.

---

## 9.6 Los preajustes meteorológicos

Tecla `N`. Cada preajuste toca **cuatro cosas a la vez**, porque en la
atmósfera real van siempre juntas:

| Preajuste | Viento | Dirección | Turbulencia | Térmicas | ΔISA |
|-----------|--------|-----------|-------------|----------|------|
| CALMA / ISA | 0 | — | 0 | 0 | 0 |
| BRISA / ISA+5 | 6 m/s | 250° | 0,30 | 1,6 | +5 K |
| DÍA CALUROSO ISA+25 | 10 m/s | 210° | 0,55 | 4,5 | +25 K |
| TORMENTA / ISA−10 | 22 m/s | 300° | 1,00 | 6,0 | −10 K |

**Por qué van juntos:** un día caluroso tiene aire menos denso *y* térmicas
fuertes, porque ambas cosas vienen del mismo sol. Una tormenta tiene viento
fuerte *y* turbulencia *y* aire frío. Modelarlos por separado permitiría
combinaciones que no existen en la naturaleza.

---

## 9.7 Efecto suelo

Ya tratado en el Volumen 03 § 3.7. Resumen operativo:

$$\frac{C_{Di,suelo}}{C_{Di,\infty}} = \frac{(16h/b)^2}{1+(16h/b)^2}$$

A 1,4 m de altura (h/b = 0,1) la resistencia inducida cae un 28 %. En la
recogida del aterrizaje, el avión **flota**: no quiere posarse.

---

## 9.8 El tren de aterrizaje

Ya tratado en el Volumen 05 § 5.9. Puntos clave:

- Tres puntos de contacto, cada uno muelle-amortiguador
- k = 5,2×10⁵ N/m → 0,53 m de compresión en reposo
- ζ = 0,27 → subamortiguado, rebota un poco
- La velocidad de cada punto incluye $\boldsymbol\omega\times\mathbf{r}$
- Fricción con saturación lateral (las ruedas derrapan si se les pide demasiado)

### Aterrizaje sin tren

```python
if gear_ext < 0.5:
    Fn *= 3.0      # aterrizaje de panza: brutal
```

Sin tren, el contacto es directo contra el fuselaje: rigidez tres veces mayor,
picos de fuerza tres veces mayores. El simulador lo declara accidente si la
velocidad supera 30 m/s.

### Terreno blando

```python
if not self.env.terrain.on_runway(pos[0], pos[1]):
    mu += 0.09
```

Fuera de pista el coeficiente de fricción sube. Sales de la pista y te frenas
mucho antes... y probablemente rompas el tren.

---

## 9.9 El terreno

Ruido de valor procedural: suma de senos con distintas frecuencias
(*octavas*), amplitud decreciente:

```python
amp, freq = 320.0, 1.0/9000.0
for _ in range(5):
    self.octaves.append((amp, freq, fase_x, fase_y, anisotropía))
    amp  *= 0.48      # cada octava aporta la mitad
    freq *= 2.13      # y tiene el doble de frecuencia
```

Cinco octavas dan relieve a varias escalas: montañas grandes con colinas
encima. La razón 2,13 (y no 2,0 exacto) evita que las octavas se alineen y
produzcan patrones repetitivos visibles.

Alrededor de la pista el terreno se aplana con una gaussiana:

```python
flat = math.exp(-(d / 4200.0)**2)
return h*(1.0 - flat) + 120.0*flat
```

Y existe una versión **vectorizada** para mallar el terreno cada fotograma:

```python
def height_grid(self, north, east):
    h = np.zeros_like(north)
    for amp, freq, px, py, aniso in self.octaves:
        h += amp * np.sin(north*freq + px) * np.cos(east*freq*aniso + py)
```

Con 35×35 = 1 225 vértices por fotograma a 60 fps son 73 500 evaluaciones por
segundo. En un bucle escalar costaría más que toda la escena 3D; por bloques son
microsegundos. **Es la optimización más rentable de todo el proyecto.**

---

## 9.10 Qué mirar en el simulador

Página **2 AERO**, última fila:

```
▮ VIENTO N/E/VERT      -2 +20 +0 m/s
```

Y en el HUD: la separación **horizontal** entre la cruz blanca (morro) y el
círculo verde (trayectoria). Con β = 0 y viento cruzado, esa separación es la
**deriva**: el ángulo entre a dónde apuntas y a dónde vas.

**Experimento:** activa `TORMENTA` (`N`), vuela recto con el FBW manteniendo
β = 0 y observa la separación. Con 22 m/s de viento cruzado a 250 m/s, la
deriva es arctan(22/250) = **5°**. Verás la cruz y el círculo claramente
separados.

**Experimento 2 (aterrizaje con viento cruzado):** intenta aterrizar con
tormenta. Descubrirás por qué los pilotos aterrizan con el morro apuntando a
un lado de la pista.

---

**Anterior:** [Volumen 08 — Fly-by-wire](vol-08-control-fly-by-wire.md)
**Siguiente:** [Volumen 10 — Energía y maniobra](vol-10-energia-y-maniobra.md)
