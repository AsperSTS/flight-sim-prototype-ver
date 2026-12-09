# Volumen 15 — Terreno en GPU: muestreo, aliasing y profundidad

> Este volumen trata tres problemas que sólo aparecen cuando el mundo se dibuja
> de verdad, y que no aparecen hasta que hay un mundo que dibujar más allá del
> horizonte. Los tres son matemáticos, no artísticos: el
> **teorema del muestreo**, la **precisión del buffer de profundidad** y la
> **dispersión atmosférica**.
>
> Los tres se manifestaron como bugs visuales, y los tres se arreglaron
> entendiendo la matemática de debajo, no ajustando números hasta que se veía
> bien.

---

> **Nota (2026):** este volumen describe el renderizador de **anillos
> concentricos**, que ya no esta en el codigo. Al escalar el mundo a 256 km y
> meter rios, lagos y biomas, la malla de anillos y los props empezaron a
> pelearse: costuras entre anillos, losas de agua inclinadas en las orillas y
> un corte recto en el mar. La solucion fue dejar de adaptar el renderizador
> propio y **copiar el quadtree de `proceduralworldrust` (minimal3d)**:
> nodos de 20x20 cuadrados con faldones, shaders de terreno/agua/props y
> vegetacion repartida por bioma. Vive en `src/view/pw/`, y `TerrainMesh`
> solo traduce camara, niebla y luz. Los tres problemas que cuenta este
> volumen (Nyquist, precision de profundidad y bruma) siguen siendo las
> razones de fondo del diseno actual, asi que el texto se conserva.

## 15.1 El síntoma: "las montañas cambian de forma solas"

La primera versión del terreno en C++ hacía lo siguiente:

1. Tomar el tamaño de celda en función de la altura: `c = 95 · 2^round(log₂(1 + h/1400))`.
2. Anclar una rejilla de 97×97 vértices **a la posición del avión**.
3. Evaluar la altura del terreno en cada vértice.

Y producía tres defectos que parecían independientes:

- El relieve se veía **borroso**, "como una pintura al óleo".
- **No había sensación de velocidad**.
- Las formas **cambiaban solas** y **parpadeaban**.

Son el mismo defecto. Y tiene nombre.

---

## 15.2 Nyquist: por qué una montaña muestreada mal deja de ser esa montaña

El terreno es una función continua `h(n, e)` construida como suma de octavas de
ruido (`Terrain::fbm`, en `core/world.cpp`):

```
fbm(n,e) = Σ  aᵢ · sin(fᵢ·uᵢ + pᵢ) · cos(fᵢ·vᵢ + qᵢ)
          i=1..6
```

Cada octava tiene una **frecuencia angular** `fᵢ` en rad/m, y por tanto una
longitud de onda `λᵢ = 2π/fᵢ`. Con los valores reales del escenario:

| Octava | `f` (rad/m) | `λ = 2π/f` |
|--------|-------------|------------|
| 1 | 7,14·10⁻⁵ | 88,0 km |
| 2 | 1,55·10⁻⁴ | 40,5 km |
| 3 | 3,36·10⁻⁴ | 18,7 km |
| 4 | 7,30·10⁻⁴ | 8,6 km |
| 5 | 1,58·10⁻³ | 4,0 km |
| 6 | 3,44·10⁻³ | **1,83 km** |

Pero `height()` no llama a `fbm` sólo con las coordenadas crudas. La rugosidad
de la cordillera usa coordenadas **multiplicadas por 3,1**:

```cpp
mountains += 900.0 * ridge * fbm(n * 3.1, e * 3.1);
```

lo que divide todas las longitudes de onda por 3,1. Y los barrancos radiales del
volcán son angulares, con 22 ciclos por vuelta, así que su longitud de onda
depende del radio: `λ = 2πr/22 ≈ 0,29·r`.

| Rasgo | λ más corta |
|-------|-------------|
| Rugosidad de la cordillera | 1828/3,1 = **590 m** |
| Picos longitudinales | 1828/2,4 = 762 m |
| Barrancos del volcán a 2 km del eje | 571 m |
| Barrancos del volcán a 500 m del eje | **143 m** |

El **teorema del muestreo de Nyquist-Shannon** dice que para reconstruir una
señal de frecuencia máxima `f_max` hay que muestrearla a más de `2·f_max`. En
términos de distancia: el paso de muestreo debe ser **menor que la mitad de la
longitud de onda más corta**.

```
paso  <  λ_min / 2  =  590 / 2  ≈  295 m      (en general)
paso  <  143 / 2    ≈   70 m                  (en las laderas del volcán)
```

Con celdas de **380 m** —que es lo que daba la fórmula a 2 500 m de altura—
estábamos por encima del límite en todo el mapa, y **cinco veces** por encima en
el volcán, que es justo el accidente que más se mira.

### Qué pasa cuando incumples Nyquist

No es que "se pierda detalle". Es peor: la señal de alta frecuencia **se
disfraza de señal de baja frecuencia**. Es el fenómeno de *aliasing*, el mismo
por el que las ruedas de un carro giran hacia atrás en una película.

Un ejemplo unidimensional que se puede comprobar con una calculadora. Sea una
cresta de 600 m de longitud de onda, muestreada cada 400 m:

```
h(x) = sin(2π x / 600)
```

| x (m) |    0 |  400 |  800 | 1200 | 1600 | 2000 | 2400 |
|-------|------|------|------|------|------|------|------|
| h(x)  | 0,00 |−0,87 |+0,87 | 0,00 |−0,87 |+0,87 | 0,00 |

Esos puntos **no** describen una onda de 600 m. Describen una onda de **1 200 m**
— exactamente el doble de ancha, con las cimas en sitios donde el terreno real
no tiene ninguna. Es lo que predice la fórmula del aliasing:

```
f_alias = |f_señal − f_muestreo| = |1/600 − 1/400| = 1/1200
```

El muestreo no ha degradado la montaña: la ha **sustituido por otra montaña
distinta**, más grande y más suave.

Eso explica los dos primeros síntomas de golpe:

- **Borroso**: porque el relieve reconstruido es de baja frecuencia. No es que
  el color esté difuminado; es que la geometría real de 60 m ya no está ahí.
- **Sin sensación de velocidad**: la velocidad se percibe por **paralaje**, y el
  paralaje lo producen los objetos cercanos. Si el detalle más pequeño del
  mundo mide 380 m, a 280 m/s tardas 1,4 s en pasar uno. No hay flujo óptico.

---

## 15.3 El tercer síntoma: por qué cambiaban de forma

El aliasing por sí solo daría una montaña equivocada, pero **estable**. Lo que
la hacía cambiar era el segundo error: la rejilla estaba **anclada al avión**.

Al avanzar el avión, los puntos de muestreo se desplazaban sobre el terreno.
Con la misma cresta de 600 m y el mismo paso de 400 m, pero empezando en
`x = 100` en vez de `x = 0`:

| x (m) |  100 |  500 |  900 | 1300 | 1700 | 2100 |
|-------|------|------|------|------|------|------|
| h(x)  |+0,87 |−0,87 | 0,00 |+0,87 |−0,87 | 0,00 |

Compárala con la tabla anterior: **otra montaña**. Donde antes había un valle
ahora hay una cima. Y sólo hemos avanzado 100 metros.

**La montaña reconstruida depende de dónde estés**, no sólo de dónde esté la
montaña. Por eso los picos crecían y se encogían: cada fotograma dibujaba una
interpretación diferente del mismo relieve.

Y al cambiar de altura, el tamaño de celda saltaba de 190 a 380 m de golpe, con
lo que el paisaje entero se recomponía en un fotograma.

### La regla que se deduce

> Un vértice del terreno debe caer **siempre en el mismo punto del mundo**,
> independientemente de dónde esté el observador.

Eso se consigue anclando la rejilla a una **red absoluta**: en vez de

```cpp
origen = pos_avion − R·c                    // se mueve continuamente
```

se hace

```cpp
k      = floor(pos_avion / (2c))            // índice entero de celda
origen = k·(2c) − R·c                       // sólo salta de celda en celda
```

Ahora el anillo se desplaza a saltos de una celda, pero **los vértices caen
siempre en múltiplos de `c`**. El relieve deja de deformarse. El movimiento del
anillo es invisible porque los vértices nuevos que entran por un borde tienen
exactamente la altura que les corresponde.

---

## 15.4 Anillos concéntricos: detalle donde se ve

Queda el conflicto de fondo: Nyquist exige celdas pequeñas, y un alcance de
100 km con celdas de 40 m serían `(2·100000/40)² = 25·10⁹` celdas. Imposible.

Pero el requisito no es uniforme. Lo que importa no es el tamaño de la celda en
metros, sino **el tamaño que ocupa en pantalla**. Una celda de 40 m a 1 km de
distancia y una de 2 560 m a 64 km subtienden el mismo ángulo:

```
ángulo ≈ tamaño / distancia
40/1000 = 0.040 rad          2560/64000 = 0.040 rad
```

Es decir: **el detalle que hace falta decrece con la distancia exactamente al
mismo ritmo al que crece el alcance**. Esa proporcionalidad es lo que permite
resolver el problema con anillos concéntricos:

| Anillo | Celda `c` | Alcance `R·c` | Celdas dibujadas |
|--------|-----------|---------------|------------------|
| 0      | 40 m      | 1,6 km        | 80×80 = 6 400    |
| 1      | 80 m      | 3,2 km        | 80²−36² = 5 104  |
| 2      | 160 m     | 6,4 km        | 5 104            |
| 3      | 320 m     | 12,8 km       | 5 104            |
| 4      | 640 m     | 25,6 km       | 5 104            |
| 5      | 1 280 m   | 51,2 km       | 5 104            |
| 6      | 2 560 m   | 102,4 km      | 5 104            |

**Coste total: ~37 000 celdas, ~74 000 triángulos, para 102 km de alcance.**
Cada anillo nuevo *duplica* el alcance por un coste *constante*. El alcance
crece exponencialmente y el coste linealmente.

Cada anillo se ancla a su propia red absoluta (`2c`), y cada uno se reconstruye
sólo cuando el avión cruza una celda **suya**. El anillo interior se rehace a
menudo (celdas de 40 m); el exterior, casi nunca. El coste se reparte solo, sin
programar nada para repartirlo.

### El agujero central y por qué se recorta de más

Los anillos exteriores dejan hueco el centro, que ya cubre el anillo interior.
Pero cada anillo se ancla a **su propia** red, así que sus centros no coinciden:
pueden diferir hasta `c/2` en cada eje.

Si el hueco fuera exactamente del tamaño teórico, ese desfase abriría una
rendija al vacío. Por eso el hueco se recorta **dos celdas por dentro**:

```
hueco = índices [R/2 + 2,  3R/2 − 2)
```

Con eso, el anillo exterior siempre solapa al interior en al menos media celda.
Se prefiere un solapamiento pequeño a un agujero: un solapamiento se resuelve
(§ 15.5), un agujero es cielo donde debería haber suelo.

---

## 15.5 El buffer de profundidad: por qué el mar tapaba la montaña

Segundo bug, distinto origen. Al añadir un plano de mar que continuara más allá
de la malla, aparecieron manchas grises que tapaban el terreno cercano. El plano
estaba 3 m **por debajo** del terreno, así que "debería" perder siempre.

La causa es cómo se almacena la profundidad. La proyección perspectiva no guarda
`z` lineal, sino `1/z` reescalado. Para planos de recorte `n` (cercano) y `f`
(lejano), el valor que va al buffer es:

```
        f + n        2fn        1
z_buf = ─────  −  ───────── · ───
        f − n       f − n      z
```

La consecuencia práctica: la resolución se concentra brutalmente cerca del
observador. La separación mínima distinguible a distancia `z`, con un buffer de
`b` bits, es aproximadamente:

```
Δz  ≈  z² · (1/n − 1/f) / 2^b   ≈   z² / (n · 2^b)
```

Con `n = 1 m`, `b = 24` y `z = 20 km`:

```
Δz ≈ (2·10⁴)² / (1 · 1,68·10⁷) ≈ 24 m
```

**24 metros.** Dos superficies separadas 3 m a 20 km de distancia caen en el
mismo valor de profundidad y se disputan cada píxel según los errores de
redondeo. Eso es el z-fighting, y es exactamente lo que se veía.

### Las dos correcciones

**1. Subir el plano cercano.** La fórmula depende de `n` en el denominador, no
de la diferencia `f − n`. Pasar de `n = 0,01` (el valor por defecto de raylib) a
`n = 4 m` mejora la precisión **400 veces**. En un simulador de vuelo no hay
nada a menos de 4 m de la cámara (en cabina no se dibuja el propio avión), así
que no se pierde nada.

**2. No solapar lo que no hace falta.** El mar del horizonte se convirtió en un
**anillo** que empieza donde acaba la malla. Sin solapamiento no hay nada que
disputar. Es la solución robusta: no depende de la precisión disponible.

Para el solapamiento que sí es necesario (entre anillos de terreno, § 15.4) se
usa un **sesgo vertical** de 0,45 m por nivel. En la banda compartida gana
siempre el anillo más fino, que es el que tiene mejor información. Son
centímetros vistos desde kilómetros.

> **Nota sobre el plano lejano.** `BeginMode3D` de raylib fija `f = 1000 m` por
> constante de compilación. Con ese valor, un avión a 2 500 m no ve el suelo:
> está entero fuera del tronco de visión. La pantalla se ve toda de color cielo.
> Es el primer bug que hubo que arreglar, y no tenía nada que ver con la
> distancia de renderizado del terreno.

---

## 15.6 Perspectiva aérea: la bruma no es un efecto, es física

Entre el observador y una montaña a 50 km hay 50 km de aire. Ese aire dispersa
luz (Rayleigh, volumen 14), y lo hace de dos formas:

1. **Extingue** la luz que viene del objeto.
2. **Añade** luz dispersada desde el sol hacia el observador.

El resultado es la ley de transferencia radiativa, en su forma más simple:

```
L_observado = L_objeto · e^(−βd)  +  L_cielo · (1 − e^(−βd))
```

donde `β` es el coeficiente de extinción y `d` la distancia. Cuando `d → ∞`, el
color observado tiende a `L_cielo`: **lo muy lejano tiene el color del cielo**.
Por eso las montañas lejanas se ven azuladas y pálidas, y por eso ese efecto se
llama *perspectiva aérea* desde el Renacimiento: es una de las señales más
fuertes de distancia que usa el ojo.

En el simulador se aprovecha ese hecho real con doble propósito:

```cpp
f  = clamp((d/R − base) / (1.05 − base), 0, 1)
k  = f² · 0.96
color = color · (1−k) + color_horizonte · k
```

- **Es correcto**: reproduce la mezcla hacia el color del cielo con la distancia.
- **Y además esconde el borde**: cuando la malla llega a su límite, ya es
  indistinguible del horizonte. No hay línea recta que delate dónde acaba el
  mundo.

Se usa `f²` en vez de `f` porque la exponencial `1 − e^(−βd)` arranca con
pendiente nula y crece luego; un cuadrado la imita mejor que una recta, y evita
que aparezca una banda gris nítida donde empieza la bruma.

---

## 15.7 Aliasing otra vez, ahora en el color

El moteado que da textura al terreno son dos senos incomensurables:

```cpp
fine  = sin(n·0.017) · cos(e·0.019)     // λ ≈ 370 m
micro = sin(n·0.083) · cos(e·0.091)     // λ ≈ 75 m
```

El término `micro` sólo se aplica en los **dos anillos interiores**. La razón es
la misma sección 15.2: en el anillo 3 la celda mide 320 m, muy por encima del
límite de Nyquist para una onda de 75 m. Aplicarlo allí no produciría textura,
produciría **parpadeo**: manchas que cambian de sitio cada vez que la rejilla se
desplaza.

> **La regla general:** nunca introduzcas una frecuencia espacial más fina que
> tu rejilla. Ni en la geometría, ni en el color. El resultado no es "algo más
> de detalle", es ruido que se mueve solo.

Lo mismo vale para el bosque: por encima de 4 200 m de altura no se dibuja
ningún pino, porque cada uno cubriría menos de un píxel y el resultado sería
centelleo.

---

## 15.8 Resumen operativo

| Problema | Causa matemática | Solución |
|----------|------------------|----------|
| Relieve borroso | Muestreo por debajo de Nyquist | Celdas de 40 m cerca |
| Sin sensación de velocidad | Sin detalle que produzca paralaje | Celdas finas + bosque |
| Formas que cambian solas | Rejilla anclada al observador | Anclaje a red absoluta |
| Todo se ve cielo | Plano lejano en 1 000 m | Proyección reescrita |
| Manchas que tapan el terreno | `Δz ≈ z²/(n·2^b)` | Plano cercano a 4 m, sin solapes |
| Borde recto del mundo | — | Bruma cuadrática hacia el horizonte |
| Moteado que centellea | Color por encima de Nyquist | Micro-ruido sólo en anillos finos |

**La lección transversal:** los siete problemas se veían como fallos gráficos y
ninguno se arregló tocando colores. Todos eran consecuencias de dos ecuaciones:
el criterio de Nyquist y la distribución hiperbólica de la profundidad.

---

## 15.9 Para comprobarlo en el simulador

1. **Ver el aliasing.** Ajustes → `DETALLE CERCANO` a 90 m y vuela bajo sobre la
   cordillera. Las crestas cambian de forma al avanzar. Bájalo a 25 m: se
   quedan quietas.
2. **Medir el coste real.** `F5`/`F6` cambian el número de anillos. De 3 a 7
   anillos el alcance pasa de 12 a 102 km. Mira los fps: apenas se mueven.
   Cada anillo cuesta lo mismo.
3. **Provocar el z-fighting.** No se puede desde los ajustes, y es a propósito:
   el anillo del horizonte nunca solapa la malla. Pero se ve la geometría del
   problema poniendo la distancia de visión al mínimo y mirando al horizonte:
   la transición malla → mar ocurre donde acaba la bruma, sin costura.
4. **Aislar la perspectiva aérea.** `F8` la quita y la pone. Sin ella el mundo
   parece un diorama: la distancia deja de leerse.

---

**Anterior:** [Volumen 14 — Tierra, luz y clima](vol-14-tierra-luz-y-clima.md)
**Siguiente:** [Volumen 16 — Balística y guiado](vol-16-balistica-y-guiado.md)
