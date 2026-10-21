# Volumen 12 — Experimentos guiados

> 18 experimentos para *ver* cada volumen en el simulador. Cada uno indica qué
> tocar, qué mirar y qué deberías observar. Si lo que ves no coincide, o has
> hecho algo distinto o has encontrado un error: ambas cosas son interesantes.

Ejecuta con `./compilar.sh volar`, elige el escenario en el menú, y ten a mano
`F1` para el manual de mandos.

---

## Serie A — Fuerzas y equilibrio *(Volúmenes 03 y 06)*

### A1 · Las cuatro fuerzas, en directo

**Preparación:** inicio en el aire · página `1 FUERZAS` · cámara `ORBITA` (`C`)
· vectores activos (`H`).

**Qué hacer:** vuela estabilizado y observa las seis flechas alrededor del
avión.

**Qué deberías ver:**
- La verde (sustentación) y la azul (peso) casi iguales y opuestas.
- La ámbar (empuje) y la roja (resistencia) casi iguales y opuestas.
- La blanca (resultante) muy corta: el avión está en equilibrio.

**Ahora corta el gas.** La ámbar se encoge, la blanca crece hacia atrás, el
avión frena. Ese es el desequilibrio T < D dibujado.

---

### A2 · El precio de sustentar

**Preparación:** página `2 AERO`.

**Qué hacer:** anota `INDUCIDA` y `PARASITA`. Tira de la palanca hasta 4 G.

**Qué deberías ver:** `PARASITA` **no se mueve**. `INDUCIDA` se dispara.

**Por qué:** la resistencia inducida va con $C_L^2$. Cuadruplicar la G
multiplica la inducida por **16**. La parásita no depende de la sustentación.

Estás viendo la diferencia entre dos mecanismos físicos distintos que la gente
suele meter en el mismo saco.

---

### A3 · La identidad del viraje: n = 1/cos φ

**El experimento central del simulador.**

**Preparación:** página `1 FUERZAS` · vectores activos.

**Qué hacer:** alabea exactamente a 60° y suelta la palanca. El fly-by-wire
compensa el viraje solo.

**Qué deberías ver:** `VERTICAL nz` se estabiliza en **2,00 g**.

**Comprueba:** 1/cos(60°) = 1/0,5 = 2,00. ✓

**Repite con:** 30° → 1,15 g · 45° → 1,41 g · 75° → 3,86 g.

El simulador no impone esa relación en ningún sitio del código: emerge de
integrar Newton-Euler. Que salga exacta es la mejor prueba de que la física
está bien.

---

### A4 · Ver la fuerza centrípeta

**Preparación:** cámara `ORBITA`, mirando el avión desde arriba · página
`3 ENERGIA`.

**Qué hacer:** mantén un viraje a 60°.

**Qué deberías ver:** el vector **violeta** apunta hacia el centro de la
circunferencia que estás describiendo. No hacia afuera. **La centrífuga no se
dibuja porque no existe** (Volumen 06 § 6.3).

Comprueba que `ALABEO PARA ESTE GIRO` ≈ tu alabeo real. Si coinciden, el
viraje es coordinado y nivelado.

---

### A5 · El radio de viraje

**Preparación:** página `3 ENERGIA`.

**Qué hacer:** vira a 60° y anota `RADIO DE VIRAJE` y la TAS.

**Comprueba:** $R = v^2/(g\tan 60°) = v^2/16{,}98$.

Con 250 m/s: R = 3 681 m. Debería coincidir dentro de un pequeño margen.

**Ahora vira a 60° pero al doble de velocidad.** El radio se multiplica por
**cuatro**, no por dos. Va con $v^2$.

---

### A6 · G-LOC

**Preparación:** página `3 ENERGIA`.

**Qué hacer:** mantén 7 G durante 15 segundos seguidos.

**Qué deberías ver:** `TOLERANCIA A G RESTANTE` baja, `ESTADO VISUAL` pasa por
VELO GRIS → VISIÓN EN TÚNEL, y la pantalla se cierra desde los bordes.

**Ahora prueba lo contrario:** un tirón de 9 G que dure sólo 2 segundos. Casi
no pasa nada.

**Por qué:** hay ~5 segundos de reserva de oxígeno cerebral. **La exposición
acumulada importa más que el pico.**

---

## Serie B — Atmósfera y velocidad *(Volumen 02)*

### B1 · Las cuatro velocidades

**Preparación:** página `1 FUERZAS`, bloque `01 ESTADO`.

**Qué hacer:** sube de 1 000 m a 12 000 m manteniendo la TAS constante.

**Qué deberías ver:** la CAS **se desploma** mientras la TAS no se mueve. El
Mach **sube** aunque no aceleres.

**Por qué:** la CAS depende de la densidad; el Mach, de la temperatura. A
11 km hay un 30 % del aire y el sonido va un 13 % más lento.

---

### B2 · El día caluroso alarga la pista

**Qué hacer:** desde el menú, `AJUSTES` → METEOROLOGÍA = `CALMA / ISA`. Inicio
en pista. Gas al máximo con postcombustión y cronometra hasta rotar.

Repite con `DÍA CALUROSO ISA+25`.

**Qué deberías ver:** la carrera es notablemente más larga.

**Por qué:** ISA+25 reduce la densidad un 8 %. Menos sustentación, menos
empuje. Ambos efectos suman.

---

### B3 · Estrellas de día

**Qué hacer:** sube por encima de 12 000 m y mira hacia arriba (trackpad).

**Qué deberías ver:** el cielo se vuelve negro y aparecen estrellas.

**Por qué:** el azul del cielo es luz dispersada por el aire. A 12 km has
dejado atrás el 75 % de la atmósfera. Los pilotos del U-2 y del SR-71
describían exactamente esto.

---

## Serie C — Pérdida y ángulo de ataque *(Volumen 03)*

### C1 · Ver el ángulo de ataque dibujado

**Preparación:** cámara `CABINA` (`C`).

**Qué hacer:** compara la **cruz blanca** (hacia dónde apunta el morro) con el
**círculo verde** (hacia dónde te mueves).

**Qué deberías ver:** la separación **vertical** entre ambos es α, a escala
real. Tira de la palanca: se separan más. Empuja: se juntan.

**Este es el símbolo más didáctico del simulador.** El avión nunca va
exactamente a donde apunta.

---

### C2 · La pérdida no es cuestión de velocidad

**Qué hacer:** a Mach 0,9, tira bruscamente a fondo.

**Qué deberías ver:** con el fly-by-wire conectado, el limitador te para en
~26° de α y no entras en pérdida. **Desconéctalo con `F`** y repite: entras en
pérdida a 900 km/h.

**Por qué:** se entra en pérdida por **exceder el ángulo de ataque crítico**,
no por ir despacio. Se llama pérdida acelerada.

---

### C3 · La sustentación de vórtice

**Preparación:** `F` para desactivar el FBW, o `X` para modo supermaniobra.

**Qué hacer:** frena a baja velocidad y sube el morro progresivamente mirando
`CL` en la página `2 AERO`.

**Qué deberías ver:** `CL` sigue creciendo mucho más allá de 15°, hasta unos
38°, y ahí **se derrumba de golpe**.

**Por qué:** el vórtice de borde de ataque succiona el extradós hasta que
estalla (*vortex burst*). Es lo que hace posible la cobra de Pugachov.

---

### C4 · Efecto suelo

**Preparación:** página `2 AERO`, fila `EFECTO SUELO`.

**Qué hacer:** aproxima a la pista con el tren fuera y observa el número en
los últimos metros.

**Qué deberías ver:** pasa de 1,000 a ~0,50 en el último segundo, y el avión
**flota**: no quiere posarse.

**Por qué:** el suelo impide que los vórtices de punta se desarrollen; la
resistencia inducida se desploma.

---

## Serie D — Control y estabilidad *(Volúmenes 04 y 08)*

### D1 · Apagar el fly-by-wire

**El experimento que más enseña de todo el simulador.**

**Qué hacer:** en vuelo estabilizado a velocidad media, pulsa `F`.

**Qué deberías ver:** el avión empieza a cabecear en una oscilación de ~2,7 s
de periodo que **crece** en cada ciclo. Si intentas corregir, probablemente
empeoras.

**Por qué:** el amortiguamiento natural del modo de periodo corto es ζ ≈ 0,06.
Tu tiempo de reacción (~0,3 s) está justo en el peor sitio: entras en
resonancia. Eso es una **oscilación inducida por el piloto** (PIO), y así se
pierden aviones reales.

Pulsa `F` otra vez y observa cómo el ordenador lo recupera en menos de un
segundo.

---

### D2 · Ver trabajar al ordenador

**Preparación:** página `4 SISTEMAS`, sección `05 MANDOS`.

**Qué hacer:** vuela recto y nivelado **sin tocar absolutamente nada**.

**Qué deberías ver:** las cinco barras se mueven constantemente.

**Por qué:** eso es el fly-by-wire equilibrando un avión inestable, 240 veces
por segundo, para que a ti te parezca que "simplemente vuela recto".

---

### D3 · El empuje vectorial

**Preparación:** página `4 SISTEMAS`, fila `MEZCLA DE TOBERA`.

**Qué hacer:** vuela rápido (mezcla ≈ 25 %), luego frena mucho.

**Qué deberías ver:** la mezcla sube hasta ~79 %.

**Ahora desactívalo con `T`** a baja velocidad y comprueba lo que cuesta
controlar el morro.

**Por qué:** la eficacia aerodinámica va con $\bar q \propto V^2$ y desaparece
al frenar. El empuje no depende de la velocidad.

---

### D4 · Fallo de motor

**Qué hacer:** en vuelo estabilizado, pulsa `K`. Mira `TIMONES` en la página 4.

**Qué deberías ver:** el timón se desplaza solo para compensar la guiñada.

**Ahora desconecta el FBW con `F`** y comprueba lo que cuesta hacerlo a mano.

**Por qué:** 147 kN a 1,35 m del eje son 198 kN·m de guiñada constante.

---

### D5 · Acoplamiento inercial

**Preparación:** modo supermaniobra activo (`X`).

**Qué hacer:** sube el morro a α alto y **luego** mete alabeo a fondo.

**Qué deberías ver:** el avión guiña sin que se lo pidas.

**Por qué:** el término $\boldsymbol\omega\times(\mathbf{I}\boldsymbol\omega)$
de la ecuación de Euler. Este fenómeno mató a varios pilotos de pruebas en los
años 50. El FBW normalmente limita la razón de alabeo a α alto para evitarlo.

---

## Serie E — Energía *(Volúmenes 07 y 10)*

### E1 · Altura y velocidad son intercambiables

**Preparación:** página `3 ENERGIA`.

**Qué hacer:** anota `ALTURA DE ENERGIA`. Corta el gas. Tira suavemente hasta
subir 1 000 m. Vuelve a mirar.

**Qué deberías ver:** ha bajado **mucho menos de 1 000 m**: sólo lo que se ha
comido la resistencia.

**Por qué:** la altura que ganaste la pagaste con velocidad, no con energía.

---

### E2 · El coste real de virar

**Qué hacer:** vuela a Mach 0,8 con gas militar y anota `Ps`. Mete 9 G.

**Qué deberías ver:** `Ps` se vuelve rojo y muy negativo. La velocidad cae en
picado.

**Por qué:** la resistencia se multiplica por 5-8. Estás viendo por qué el
combate aéreo es una guerra por la energía y no por la posición.

---

### E3 · Buscar la velocidad de esquina

**Qué hacer:** a baja cota, tira a fondo y cronometra un giro de 360° usando
el rumbo del HUD. Prueba a 250, 350 y 500 kt CAS.

**Qué deberías ver:** el giro **más rápido** está en torno a 350 kt, no en el
extremo.

**Por qué:** por debajo, el ala no da 9 G; por encima, $\dot\psi = g\sqrt{n^2-1}/V$
decrece con V. Acabas de medir la velocidad de esquina de tu avión, el dato
táctico más importante de un caza.

---

### E4 · El efecto ram

**Preparación:** página `4 SISTEMAS`, fila `EMPUJE TOTAL`.

**Qué hacer:** acelera de Mach 0,8 a Mach 1,8 en horizontal, **sin tocar el
gas** (100 % militar, sin postcombustión).

**Qué deberías ver:** el empuje **sube** aunque no toques nada.

**Por qué:** a Mach 2, la toma comprime el aire casi 8 veces antes del
compresor. El motor traga mucha más masa.

---

### E5 · El límite es térmico, no de empuje

**Preparación:** página `4 SISTEMAS`, sección `04 TERMICA`.

**Qué hacer:** mantén Mach 2 durante un minuto. Luego empuja a Mach 2,3.

**Qué deberías ver:** `TEMP. REVESTIMIENTO` sube hasta la zona ámbar y aparece
la alerta `REVESTIMIENTO SOBRECALENTADO`.

**Por qué:** $T_t = T(1+0{,}2M^2)$. A Mach 3 el aire llega al morro a 333 °C
aunque fuera esté a −56 °C. **Por eso el Su-57 no vuela a Mach 3: se
derretiría, no le falta empuje.** Es uno de los hechos más contraintuitivos de
la aeronáutica.

---

## Serie F — Entorno *(Volumen 09)*

### F1 · La deriva por viento

**Preparación:** `AJUSTES` → METEOROLOGÍA = `TORMENTA`. Cámara `CABINA`.

**Qué hacer:** vuela recto y compara la cruz blanca con el círculo verde.

**Qué deberías ver:** están separados **horizontalmente** aunque el derrape
(`BETA`, página 2) sea cero.

**Por qué:** esa separación es la **deriva**: el ángulo entre a dónde apuntas
y a dónde vas sobre el suelo. Con 22 m/s de viento cruzado a 250 m/s son unos
5°.

---

### F2 · Aterrizar con viento cruzado

**Qué hacer:** con `TORMENTA` activa, intenta aterrizar en la pista.

**Qué deberías ver:** para mantenerte en el eje tienes que apuntar el morro a
un lado.

**Por qué:** es exactamente lo que hacen los pilotos reales. Se llama
*crabbing*.

---

## Serie G — Numérico *(Volúmenes 00 y 05)*

### G1 · Ver la física a cámara lenta

**Qué hacer:** pulsa `[` varias veces para bajar a ×0,05.

**Qué deberías ver:** puedes seguir a ojo cómo se desarrolla una oscilación de
cabeceo o cómo el tren absorbe una toma.

Es la mejor forma de estudiar transitorios rápidos. `]` vuelve al tiempo real.

---

### G2 · Los tests como experimento

**Qué hacer:** en la terminal:

```bash
./compilar.sh pruebas
```

**Qué deberías ver:** once grupos de comprobaciones, todas `[OK]`. En
particular:

```
[OK] n concuerda con 1/cos(alabeo)    -> nz=2.01  teorico=2.01
[OK] R concuerda con v^2/(g tan phi)  -> R=6140  teorico=6182
[OK] energia conservada mejor que 0.5% -> deriva max=0.0861 %
```

**Por qué importa:** el primero compara integrar las ecuaciones completas
contra una identidad analítica exacta. El último mide el error puro del
integrador RK4. Son la garantía de que lo que ves en pantalla es física y no
una animación.

---

## Tabla de mandos, para tener a mano

| Tecla | Acción |
|-------|--------|
| `W` `S` | Cabeceo (morro abajo / arriba) |
| `A` `D` | Alabeo |
| `Q` `E` | Guiñada (pedales) |
| `Mayús` `Ctrl` | Gas |
| `Tab` | Postcombustión |
| `G` `V` `B` `Espacio` | Tren · flaps · aerofrenos · frenos |
| `F` | Fly-by-wire on/off |
| `X` `T` `K` | Supermaniobra · empuje vectorial · fallo de motor |
| `C` `Z` `rueda` | Cámara · centrar vista · zoom |
| `H` `J` `M` | Vectores · traza · radar |
| `,` `.` | Alcance del radar |
| `1`-`4` | Páginas de la leyenda |
| `P` `[` `]` | Pausa · cámara lenta · tiempo normal |
| `R` / `Mayús+R` | Reiniciar en aire / en pista |
| `N` | Cambiar meteorología |
| `F1` | Manual de mandos |
| `Esc` | Volver al menú |

---

**Anterior:** [Volumen 11 — Cómo se dibuja el mundo](vol-11-render-3d.md)
**Siguiente:** [Volumen 13 — Arquitectura del proyecto](vol-13-arquitectura.md)
