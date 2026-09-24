# Volumen 02 — La atmósfera

> El avión no vuela en el vacío ni en un fluido uniforme. Vuela en un océano
> de aire cuya densidad cae exponencialmente con la altura. Casi todo lo raro
> que hace un avión al subir viene de aquí.

---

## 2.1 El único número que importa: la densidad

Toda fuerza aerodinámica —sustentación, resistencia, momentos— es proporcional
a la **presión dinámica**:

$$\boxed{\ \bar{q} = \tfrac{1}{2}\rho V^2\ }$$

donde ρ es la densidad del aire (kg/m³) y V la velocidad respecto al aire
(m/s). Las unidades son pascales: es una presión.

Ejemplo con el Su-57 a nivel del mar, 200 m/s:

$$\bar{q} = \tfrac{1}{2}(1{,}225)(200)^2 = 24\,500\ \text{Pa}$$

Y la sustentación es

$$L = \bar{q}\, S\, C_L = 24\,500 \times 78{,}8 \times C_L$$

Para sostener 28 000 kg (275 kN) hace falta $C_L = 0{,}142$: muy poco, el ala
va sobrada. Ahora sube a 11 000 m, donde ρ = 0,365 kg/m³, a la misma velocidad:

$$\bar{q} = \tfrac{1}{2}(0{,}365)(200)^2 = 7\,300\ \text{Pa} \quad\Rightarrow\quad C_L = 0{,}478$$

**El mismo avión a la misma velocidad necesita 3,4 veces más coeficiente de
sustentación.** Y como $C_L$ crece con el ángulo de ataque, tiene que volar
con el morro mucho más alto. De ahí que los aviones tengan un techo: llega un
punto en que ni con α máximo hay sustentación suficiente.

---

## 2.2 La atmósfera estándar internacional (ISA)

La atmósfera real cambia cada día. Para poder comparar aviones, en 1952 se
definió una atmósfera de referencia. El simulador la implementa hasta 32 km en
[`core/atmosphere.cpp`](../raylib/src/core/atmosphere.cpp).

### Las capas

| Capa | Altura (m) | Gradiente térmico | Comportamiento |
|------|-----------|-------------------|----------------|
| Troposfera | 0 – 11 000 | −6,5 K/km | El aire se enfría al subir |
| Tropopausa | 11 000 – 20 000 | 0 | Temperatura constante: 216,65 K (−56,5 °C) |
| Estratosfera baja | 20 000 – 32 000 | +1,0 K/km | Vuelve a calentarse (ozono) |

### La física: equilibrio hidrostático

Considera una lámina de aire de espesor `dh` y área unidad. Su peso es
$\rho g\,dh$. Para que no se hunda, la presión de abajo debe superar a la de
arriba en exactamente esa cantidad:

$$\frac{dp}{dh} = -\rho g$$

Combinando con la ley de los gases ideales $p = \rho R T$:

$$\frac{dp}{p} = -\frac{g}{R\,T(h)}\,dh$$

**Caso 1: capa con gradiente térmico** $T = T_0 + L\,h$ (con L el gradiente,
p. ej. −0,0065 K/m). Integrando:

$$\boxed{\ p = p_0\left(\frac{T}{T_0}\right)^{-g/(R L)}\ }$$

**Caso 2: capa isoterma** (L = 0). Entonces T es constante y sale la
exponencial pura:

$$\boxed{\ p = p_0 \exp\left(-\frac{g(h-h_0)}{R\,T}\right)\ }$$

Y en ambos casos la densidad sale de los gases ideales:

$$\rho = \frac{p}{R\,T}$$

→ [`core/atmosphere.cpp`](../raylib/src/core/atmosphere.cpp) `atmosphere()`

```python
for (h0, T0, p0, L) in _LAYERS:
    if L != 0.0:
        T = T0 + L * (h - h0)
        p = p0 * (T / T0) ** (-G0 / (R_AIR * L))
    else:
        T = T0
        p = p0 * math.exp(-G0 * (h - h0) / (R_AIR * T0))
```

### Valores que conviene tener en la cabeza

| Altura | T (°C) | p (hPa) | ρ (kg/m³) | ρ/ρ₀ |
|--------|--------|---------|-----------|------|
| 0 m | +15,0 | 1013 | 1,225 | 1,000 |
| 3 000 m | −4,5 | 701 | 0,909 | 0,742 |
| 6 000 m | −24,0 | 472 | 0,660 | 0,539 |
| 11 000 m | −56,5 | 226 | 0,365 | 0,297 |
| 15 000 m | −56,5 | 121 | 0,195 | 0,159 |
| 20 000 m | −56,5 | 55 | 0,088 | 0,072 |

**Regla mental:** la densidad se reduce a la mitad cada ~6 km.

A 11 km —altura de crucero de un caza— sólo queda el **30 %** del aire. El
motor traga un tercio del oxígeno y el ala recibe un tercio de la presión
dinámica a igual velocidad.

---

## 2.3 La velocidad del sonido y el número de Mach

En un gas ideal la velocidad del sonido es

$$a = \sqrt{\gamma R T}$$

con γ = 1,4 para el aire. **Sólo depende de la temperatura.** Ni de la
presión ni de la densidad.

| Altura | T (K) | a (m/s) | a (kt) |
|--------|-------|---------|--------|
| 0 m | 288,15 | 340,3 | 661 |
| 11 000 m | 216,65 | 295,1 | 574 |

El número de Mach es

$$M = \frac{V}{a}$$

**Consecuencia curiosa e importante:** subir de 0 a 11 km reduce la velocidad
del sonido un 13 %. Si mantienes 250 m/s, tu Mach pasa de 0,73 a 0,85 sin
tocar el gas. Puedes acercarte al régimen transónico **sólo con subir**. Los
pilotos lo llaman "the coffin corner" cuando además la velocidad de pérdida ha
subido: la ventana entre pérdida y compresibilidad se estrecha hasta casi
cerrarse.

---

## 2.4 Las cuatro velocidades

Un avión tiene varias "velocidades" a la vez, y confundirlas es un error
clásico. El simulador las muestra todas en la página 1 de la leyenda.

### TAS — velocidad verdadera (True Air Speed)

La real, respecto a la masa de aire. Es la que entra en la física:
$\bar q = \frac12\rho\,\text{TAS}^2$.

### EAS — velocidad equivalente

$$\text{EAS} = \text{TAS}\sqrt{\frac{\rho}{\rho_0}}$$

Definida para que $\frac12\rho_0\,\text{EAS}^2 = \frac12\rho\,\text{TAS}^2$.
Es decir: **a igual EAS, igual presión dinámica**, y por tanto igual carga
estructural. Los límites de resistencia de un avión se expresan en EAS.

### CAS — velocidad calibrada (la que ve el piloto)

El anemómetro no mide velocidad: mide la diferencia entre la presión total
(la del aire frenado en el tubo de Pitot) y la estática. A partir de ahí
*supone* que está a nivel del mar.

**Subsónico** (Bernoulli compresible, ecuación de Saint-Venant):

$$p_t = p\left(1 + \frac{\gamma-1}{2}M^2\right)^{\frac{\gamma}{\gamma-1}}$$

**Supersónico**: delante del Pitot se forma una onda de choque normal, y hay
que aplicar la relación de **Rayleigh**:

$$\frac{p_t}{p} = \left[\frac{(\gamma+1)^2M^2}{4\gamma M^2 - 2(\gamma-1)}\right]^{\frac{\gamma}{\gamma-1}}\cdot\frac{1-\gamma+2\gamma M^2}{\gamma+1}$$

→ [`core/atmosphere.cpp`](../raylib/src/core/atmosphere.cpp) `cas_from_tas()`

```python
def cas_from_tas(tas, atm):
    M = tas / atm.a
    if M < 1.0:
        qc = atm.p * ((1 + 0.2 * M * M) ** 3.5 - 1.0)
    else:
        # Rayleigh: hay una onda de choque delante del tubo
        qc = atm.p * (166.921 * M ** 7 / (7 * M * M - 1) ** 2.5 - 1.0)
    return SEA_A * math.sqrt(5.0 * ((qc / SEA_P + 1.0) ** (2/7) - 1.0))
```

### GS — velocidad sobre el suelo (Ground Speed)

$$\mathbf{v}_{GS} = \mathbf{v}_{TAS} + \mathbf{v}_{viento}$$

Es la que importa para navegar, y **la única que no tiene nada que ver con la
aerodinámica**.

### El ejemplo que lo aclara todo

Su-57 a 11 000 m, 250 m/s TAS, con 30 m/s de viento en cola:

| Velocidad | Valor | Para qué sirve |
|-----------|-------|----------------|
| TAS | 250 m/s (486 kt) | Física: $\bar q$, Mach, resistencia |
| CAS | ~135 m/s (262 kt) | **Lo que ve el piloto.** Pérdida, límites |
| EAS | 136 m/s (265 kt) | Cargas estructurales |
| GS | 280 m/s (544 kt) | Navegación, tiempo de llegada |
| Mach | 0,847 | Compresibilidad, ondas de choque |

Cuatro números muy distintos para el mismo instante. **Y el más importante
para no matarse es la CAS**, porque la velocidad de pérdida en CAS es casi
constante con la altura: si despegas a 150 kt CAS, entras en pérdida a 150 kt
CAS a cualquier altitud. Eso hace el instrumento útil.

---

## 2.5 Viscosidad y número de Reynolds

La viscosidad del aire se modela con la **fórmula de Sutherland**:

$$\mu = \mu_{ref}\left(\frac{T}{T_{ref}}\right)^{3/2}\frac{T_{ref}+S}{T+S}, \qquad S = 110{,}4\ \text{K}$$

Contraintuitivamente, **la viscosidad del aire aumenta con la temperatura**
(al revés que en los líquidos): las moléculas se mueven más rápido y
transfieren más cantidad de movimiento entre capas.

Con ella se forma el número de Reynolds:

$$Re = \frac{\rho V c}{\mu}$$

donde c es la cuerda media aerodinámica (6,20 m en el Su-57). Compara fuerzas
de inercia con fuerzas viscosas.

| Situación | Re |
|-----------|-----|
| Su-57 en crucero | ~5 × 10⁷ |
| Ala de un dron pequeño | ~10⁵ |
| Insecto | ~10² |

A Re ~ 5 × 10⁷ la capa límite es **completamente turbulenta**, la fricción de
piel es predecible y el coeficiente de resistencia parásita apenas cambia. Por
eso el simulador usa un `cd0` constante: a estos Reynolds es una aproximación
buena. En un dron no lo sería.

---

## 2.6 Día caluroso: por qué las pistas se alargan en verano

El simulador tiene preajustes meteorológicos (tecla `N`) que incluyen una
desviación de temperatura respecto a ISA.

Un día ISA+25 mantiene la **presión** (la marca el barómetro) pero sube la
**temperatura**. Como $\rho = p/(RT)$, la densidad **baja**:

$$\frac{\rho_{ISA+25}}{\rho_{ISA}} = \frac{288{,}15}{313{,}15} = 0{,}92$$

Un 8 % menos de aire. Efectos en cadena, todos malos:

1. **Menos sustentación** a igual velocidad → hay que rodar más rápido para
   despegar.
2. **Menos empuje**, porque el motor traga menos masa de aire.
3. **Más distancia de despegue**: acelerar más despacio hasta una velocidad
   mayor. La carrera puede alargarse un 20-25 %.

→ [`core/environment.cpp`](../raylib/src/core/environment.cpp) `Environment.atmo()`

```python
T = a.T + self.temperature_offset
rho = a.p / (R_AIR * T)          # misma presión, más temperatura, menos densidad
snd = math.sqrt(GAMMA * R_AIR * T)
```

**Experimento** (ver Volumen 12): despega con `CALMA / ISA` y cronometra la
carrera. Repite con `DÍA CALUROSO ISA+25`. La diferencia es visible.

---

## 2.7 Gravedad: no es exactamente 9,81

$$g(h) = g_0\left(\frac{R_T}{R_T+h}\right)^2$$

A 20 km de altura g vale 9,746 m/s²: un 0,6 % menos. Despreciable para volar,
pero el simulador lo incluye porque es gratis y porque en la página 2 de la
leyenda se puede *ver* el peso aparente cambiar con la altura.

```python
def gravity(h):
    return G0 * (R_EARTH / (R_EARTH + h)) ** 2
```

---

## 2.8 Caché: por qué la atmósfera se memoriza

El integrador RK4 evalúa las derivadas 4 veces por paso, 240 pasos por
segundo: **960 llamadas por segundo** a la atmósfera, casi siempre a la misma
altura (el avión no sube 1 metro entre subpasos).

Calcular exponenciales y raíces mil veces por segundo para el mismo resultado
es desperdicio. El simulador cachea en escalones de 25 m:

```python
_CACHE = {}
def atmosphere(h):
    key = int(h / 25.0)          # escalón de 25 m
    hit = _CACHE.get(key)
    if hit is not None:
        return hit
    ...
```

El error que introduce es de ~0,3 % en densidad, mucho menor que la
incertidumbre de los coeficientes aerodinámicos. Es un intercambio deliberado
y consciente: precisión irrelevante a cambio de rendimiento real.

---

## 2.9 Qué mirar en el simulador

Página **2 AERO** de la leyenda, sección `04 EL AIRE`:

```
PRESION DINAMICA  q      35.68 kPa   ████████████░░░░░░
DENSIDAD  RHO           0.8960 kg/m3
TEMPERATURA               +0.7 C
PRESION                  704.5 hPa
VEL. DEL SONIDO          331.8 m/s
REYNOLDS  CUERDA MEDIA  9.249e+07
```

Sube desde el nivel del mar hasta 15 km mirando esos cinco números. Verás la
densidad derrumbarse, la temperatura caer hasta la tropopausa y luego
congelarse, y la presión dinámica desplomarse aunque la TAS suba.

---

**Anterior:** [Volumen 01 — Fundamentos](vol-01-fundamentos.md)
**Siguiente:** [Volumen 03 — Sustentación y resistencia](vol-03-aerodinamica.md)
