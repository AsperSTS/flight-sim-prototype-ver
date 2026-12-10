# Volumen 16 — Balística y guiado

> Capítulo del curso de un videojuego educativo. Lo que sigue es la física
> del juego: trayectorias, pérdida de energía y leyes de persecución tratadas
> como problemas de mecánica clásica, con parámetros inventados. No es
> documentación de ningún sistema real.
>
> Un cañón y un misil son dos problemas de física distintos y bonitos. El
> primero es integrar una trayectoria bajo gravedad y resistencia; el segundo es
> un problema de **persecución óptima**, y su solución —la navegación
> proporcional— es uno de esos resultados que parecen magia hasta que ves de
> dónde salen.
>
> En el simulador ambos son objetos físicos de pleno derecho: se integran con el
> mismo paso que el avión, sufren la misma atmósfera y chocan contra el mismo
> terreno.

---

## 16.1 Por qué una trazadora que miente no enseña nada

Sería mucho más fácil dibujar una línea recta desde el morro hasta donde
apuntas. Sería falso en dos sentidos, y los dos son instructivos:

1. La bala **cae**. A 900 m/s y 1 000 m de alcance, el tiempo de vuelo es
   ~1,1 s, y la caída `½gt² ≈ 6 m`. Eso es la diferencia entre acertar y no.
2. La bala **hereda la velocidad del avión**. No sale a 900 m/s respecto al
   suelo: sale a 900 m/s respecto al cañón.

El segundo punto tiene una consecuencia que sorprende y que se ve en el
simulador: **si disparas en un viraje, las trazadoras salen curvadas respecto al
morro**. No porque la bala vire (no puede, no tiene alas), sino porque cada bala
sale con la velocidad que tenía el avión en ese instante, y esa velocidad va
girando. Las balas siguen rectas; es el morro el que se ha movido.

---

## 16.2 Balística exterior: la ecuación

El proyectil de 30 mm sufre dos fuerzas. En ejes NED (z hacia abajo):

```
m dv/dt  =  m g  −  ½ ρ Cd A |v| v
```

La resistencia es **cuadrática** en velocidad, y va en dirección opuesta a `v`.
Dividiendo por la masa:

```
dv/dt  =  g  −  (ρ Cd A / 2m) · |v| · v
```

El grupo `Cd·A/m` es lo único que hace falta saber del proyectil. Se le llama
inverso del **coeficiente balístico**, y es como se tabula de verdad la
munición: no se publica el área frontal por separado, porque no es medible sin
ambigüedad.

```cpp
static constexpr double MASS = 0.39;      // kg, proyectil de 30 mm
static constexpr double CD_A = 0.00042;   // Cd·A [m²]
```

### Cuánto frena, en números

A nivel del mar (`ρ = 1,225`) y `v = 900 m/s`:

```
a_drag = (1,225 · 0,00042 / (2·0,39)) · 900²
       = 6,6·10⁻⁴ · 810 000
       ≈ 534 m/s²   ≈ 54 g
```

**La resistencia es 54 veces la gravedad** en el instante del disparo. La bala
no vuela como una parábola: frena mucho más de lo que cae. La parábola de
libro (sólo gravedad) es una aproximación pésima para un proyectil rápido.

Como `a_drag ∝ v²`, la deceleración se desploma al frenar: a 400 m/s ya sólo son
~105 m/s². Y como `ρ` cae con la altura (volumen 02), la misma bala llega mucho
más lejos a 10 km que a nivel del mar.

---

## 16.3 Por qué se integra a 240 Hz y se dibuja como segmento

Dos decisiones que parecen detalles y no lo son.

**Integración.** A 900 m/s, un paso de 1/60 s son **15 metros** de avance. Una
bala podría atravesar una ladera sin tocarla: en un paso está delante, en el
siguiente ya está detrás, y la comprobación `altura_bala < altura_terreno` nunca
se cumple. Integrando a 240 Hz el paso es de 3,75 m, comparable al tamaño de las
celdas del terreno cercano. Por eso los proyectiles se actualizan dentro de
`step_once`, junto al avión, y no una vez por fotograma.

**Dibujo.** Se dibuja el **segmento** entre la posición anterior y la actual, no
un punto:

```cpp
DrawLine3D(to_rl(b.prev), to_rl(b.pos), c);
```

Un punto por fotograma sería una sucesión de motas inconexas separadas 15 m. El
segmento es lo que el ojo ve de verdad: una trazadora es un trazo porque la
retina integra el movimiento durante la exposición. El dibujo reproduce la
percepción, no la muestra instantánea.

---

## 16.4 El misil: tres fases

El R-77 simplificado tiene las tres fases de un misil real:

| Fase | Duración | Qué pasa |
|------|----------|----------|
| **Eyección** | 0,25 s | Caída libre. Separarse del avión antes de encender. |
| **Impulso** | 6 s | Cohete a 12 kN. |
| **Planeo** | resto | Sin motor, decelerando. Vive de la energía acumulada. |

La eyección no es un detalle: encender un cohete pegado a la bahía de armas
dañaría el avión. Por eso el misil cae libre un cuarto de segundo antes de
arrancar.

La masa **cambia** durante el impulso, y eso importa:

```cpp
mass = max(mass − BURN_RATE·dt, 60.0)      // 3,5 kg/s durante 6 s
```

La aceleración es `T/m`, así que al vaciarse el propulsante la aceleración
**crece**: empieza en `12000/175 = 68,6 m/s²` (7,0 g) y termina en
`12000/154 = 77,9 m/s²` (7,9 g). Es la ecuación de Tsiolkovski en versión
simplificada: un cohete acelera cada vez más rápido a medida que se aligera.
(El límite de 60 kg del código es un suelo de seguridad; con 3,5 kg/s durante
6 s sólo se queman 21 kg, así que nunca se alcanza.)

Integrando numéricamente el lanzamiento desde 280 m/s a 2 600 m de altura, con
la resistencia incluida, el misil termina el impulso a unos **675 m/s ≈ Mach
2,2**. A partir de ahí sólo pierde energía: un misil de largo alcance no
persigue, **cae** sobre el blanco con la velocidad que acumuló.

---

## 16.5 Navegación proporcional: el resultado bonito

### El problema

Tienes un misil y un blanco que se mueve. ¿Hacia dónde apuntas?

**Persecución pura** (*pure pursuit*): apunta siempre al blanco. Es lo que hace
un perro persiguiendo a un ciclista, y es **malo**. El misil describe una curva
que lo lleva siempre por detrás, llega desde la cola y gasta el doble de energía
en girar. Contra un blanco más rápido, no llega nunca.

**Interceptación**: apunta a donde el blanco *va a estar*. Requiere resolver
dónde se cruzan las trayectorias, lo que exige conocer la velocidad del blanco,
y suponer que no cambia.

### La observación clave

Hay una tercera vía, y se basa en un hecho geométrico que cualquier marinero
conoce:

> **Si otro barco mantiene una demora constante y la distancia disminuye, vais a
> chocar.**

Es decir: dos móviles en rumbo de colisión ven la **línea de visión** entre
ellos girar con velocidad **cero**. La línea se acorta pero no rota.

Eso convierte el problema de interceptación en un problema de control trivial:
no hay que predecir nada, sólo **anular la rotación de la línea de visión**.

### La ley

```
a_comandada  =  N · V_cierre · ω_LOS
```

donde `ω_LOS` es la velocidad angular de la línea de visión y `N` la constante
de navegación (típicamente 3 a 5). En el simulador:

```cpp
const Vec3 l = rel / dist;                        // línea de visión ahora
const Vec3 omega = glm::cross(los, l) / dt;       // su velocidad de giro
Vec3 a_cmd = glm::cross(omega, vel / v) * (N_GAIN * v);
```

El producto vectorial `los × l` da un vector cuyo módulo es el seno del ángulo
girado (≈ el ángulo, para ángulos pequeños) y cuya **dirección es el eje de
rotación**. Dividir por `dt` lo convierte en velocidad angular. El segundo
producto vectorial convierte esa velocidad angular en una aceleración
perpendicular a la trayectoria — que es la única que puede curvarla sin gastar
velocidad.

### Por qué funciona tan bien

Con `N = 3` o más, la ley es **óptima** en un sentido preciso: minimiza la
aceleración total requerida contra un blanco de velocidad constante. Y tiene
tres propiedades que la hacen práctica:

1. **No necesita saber la velocidad del blanco.** Sólo la rotación aparente.
2. **Se autocorrige.** Si el blanco maniobra, `ω_LOS` cambia y la ley responde.
3. **Converge a la trayectoria de colisión**, que es la más corta y la que menos
   energía gasta.

Es la misma matemática que usa un jugador de béisbol al correr hacia una pelota:
no calcula la parábola; se mueve de forma que la pelota mantenga demora
constante en su campo visual.

### El límite estructural

Un misil no puede girar infinito. La aceleración se satura:

```cpp
if (a_mag > MAX_G · G0) a_cmd *= (MAX_G · G0) / a_mag;    // 40 g
```

Esto tiene una consecuencia táctica real: si el blanco maniobra fuerte **cerca**
del misil, la `ω_LOS` se dispara (porque `ω ≈ v_transversal / distancia`, y la
distancia es pequeña), la ley pide más de 40 g, satura, y el misil falla. Es
exactamente por eso que las maniobras evasivas se hacen en el último momento.

---

## 16.6 El enganche: por qué 30 grados

El radar sólo engancha blancos dentro de un cono de 30° alrededor del morro:

```cpp
double best_cos = std::cos(30.0 * D2R);
...
const double cosang = glm::dot(rel, nose) / d;
if (cosang > best_cos) { /* candidato */ }
```

Comparar **cosenos** en vez de ángulos no es un truco de eficiencia menor: evita
llamar a `acos` una vez por contacto, y sobre todo evita la pérdida de precisión
de `acos` cerca de 0° (su derivada es infinita ahí). La comparación
`cos θ > cos 30°` es equivalente a `θ < 30°` porque el coseno es monótono
decreciente en [0, π].

Se elige el **más cercano al eje**, no el más cercano en distancia: es lo que
hace un radar de a bordo, porque el blanco al que apuntas es el que estás
mirando.

---

## 16.7 Para verlo en el simulador

1. **La caída de la bala.** Vuela recto y nivelado a baja altura y dispara
   (`ENTER`) contra el suelo. Las trazadoras no van donde apunta la cruz fija:
   van más abajo. La diferencia crece con la distancia.
2. **La herencia de velocidad.** Entra en un viraje sostenido y dispara ráfagas
   largas. El reguero sale curvado respecto al morro: cada bala salió con la
   velocidad del avión en su instante.
3. **La resistencia contra la altura.** Dispara a nivel del mar y luego a 10 km.
   El alcance útil cambia mucho: `ρ` a 10 km es un tercio de la del suelo.
4. **Navegación proporcional.** Engancha `BLANCO-1` (aparece en rojo en el HUD y
   en el radar) y lanza con `M`. Mira la estela: el misil no apunta al blanco,
   apunta **por delante** de él. Esa desviación es la ley funcionando.
5. **La saturación.** Lanza desde muy cerca y con mucho ángulo. El misil no
   consigue girar lo suficiente: 40 g no dan para todo.

---

**Anterior:** [Volumen 15 — Terreno en GPU](vol-15-terreno-gpu-y-muestreo.md)
**Volver al** [índice](README.md)
