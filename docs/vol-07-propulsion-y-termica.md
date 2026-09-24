# Volumen 07 — Propulsión y calentamiento cinético

> Dos preguntas que parecen sin relación y tienen la misma respuesta: ¿por qué
> un avión tiene más empuje a Mach 1,8 que parado? ¿Y por qué no puede volar a
> Mach 3 aunque le sobre empuje?

Ambas se responden con lo mismo: **el aire que se frena contra el avión se
comprime y se calienta.**

---

## 7.1 Cómo produce empuje un turbofán

El motor traga aire, le añade energía y lo escupe más rápido. Por la tercera
ley de Newton, el avión recibe el empuje:

$$T = \dot{m}\left(V_{salida} - V_{entrada}\right) + (p_e - p_0)A_e$$

El primer término (cantidad de movimiento) es el dominante. Lo importante:

$$T \propto \dot{m} \propto \rho$$

**El empuje es proporcional a la masa de aire que traga.** Y esa masa depende
de la densidad. Por eso todo lo del Volumen 02 sobre la atmósfera vuelve aquí.

El Su-57 monta dos **AL-41F1** (Saturn/Lyulka):

| Parámetro | Valor |
|-----------|-------|
| Empuje militar (sin PC) | 88 kN por motor |
| Empuje con postcombustión | 147 kN por motor |
| Total con PC | **294 kN** |
| Peso del avión | 275 kN (28 000 kg) |
| **Relación empuje/peso** | **1,07** |

**T/W > 1 significa que el avión puede acelerar verticalmente.** Puede subir
en vertical ganando velocidad. Sólo un puñado de aviones lo consigue.

---

## 7.2 Lapso con la altitud

El empuje cae con la altura porque cae la densidad. La correlación empírica
habitual:

$$T(h) = T_0\left(\frac{\rho}{\rho_0}\right)^{n}, \qquad n \approx 0{,}85$$

```python
sigma = clamp(atm.rho / 1.225, 1e-4, 1.4)
alt_factor = sigma ** 0.85
```

**Por qué 0,85 y no 1,0.** Si el empuje fuera exactamente proporcional a la
densidad, el exponente sería 1. Pero al subir también baja la temperatura, y
un motor con aire más frío es **termodinámicamente más eficiente** (mayor
relación de temperaturas en el ciclo de Brayton). Esa mejora compensa
parcialmente la pérdida de densidad. El exponente 0,85 recoge el efecto neto.

Valores resultantes:

| Altura | ρ/ρ₀ | Factor de empuje | Empuje total con PC |
|--------|------|-------------------|---------------------|
| 0 m | 1,000 | 1,000 | 294 kN |
| 5 000 m | 0,601 | 0,650 | 191 kN |
| 11 000 m | 0,297 | 0,360 | 106 kN |
| 15 000 m | 0,159 | 0,210 | 62 kN |

A 15 km queda el **21 %** del empuje. Y ahí está el techo del avión: el punto
donde el empuje disponible iguala a la resistencia mínima.

---

## 7.3 El efecto ram: por qué vuelas más rápido cuanto más rápido vas

Aquí está la primera respuesta prometida.

Cuando el avión vuela rápido, el aire entra en la toma **ya comprimido** por
la propia velocidad. La toma actúa como una etapa de compresión gratuita. Esa
compresión se llama **efecto ram** (*ram* = ariete).

Cuantitativamente, la presión de remanso (la del aire completamente frenado):

$$\frac{p_t}{p} = \left(1 + \frac{\gamma-1}{2}M^2\right)^{\frac{\gamma}{\gamma-1}}$$

| Mach | $p_t/p$ | Compresión gratuita |
|------|---------|---------------------|
| 0,0 | 1,00 | ninguna |
| 0,8 | 1,52 | +52 % |
| 1,5 | 3,67 | ×3,7 |
| 2,0 | 7,82 | **×7,8** |
| 3,0 | 36,7 | ×37 |

A Mach 2 **la toma comprime el aire casi 8 veces antes de que llegue al
compresor**. El motor traga mucha más masa y el empuje sube.

El simulador lo modela con:

```python
ram = 1.0 + 0.44 * mach ** 1.55
if mach > 2.1:      # más allá, la toma se ahoga y el empuje cae
    ram *= math.exp(-2.5 * (mach - 2.1))
```

| Mach | Factor ram |
|------|------------|
| 0,0 | 1,00 |
| 1,0 | 1,44 |
| 1,8 | 2,07 |
| 2,1 | 2,35 (máximo) |
| 2,5 | 0,86 (se ahoga) |

**El Su-57 tiene más del doble de empuje a Mach 1,8 que parado.** Esa es la
respuesta a la primera pregunta.

### ¿Y por qué se ahoga pasado Mach 2,1?

Un compresor de turbina no puede tragar aire supersónico: lo destrozaría. La
toma debe frenar el aire a subsónico mediante una serie de ondas de choque
oblicuas. Ese sistema de choques está diseñado para funcionar en un rango
concreto de Mach; fuera de él, la toma "no arranca" (*inlet unstart*), el
flujo se desorganiza y el empuje se derrumba.

Esa es la razón real de que casi ningún caza pase de Mach 2,2: no es falta de
empuje ni de estructura, es que **la toma de aire deja de funcionar**. El
SR-71 llegaba a Mach 3,2 con conos móviles que reposicionaban los choques, un
sistema de una complejidad extraordinaria.

---

## 7.4 Postcombustión

La postcombustión inyecta combustible **detrás de la turbina**, en el chorro
que aún tiene oxígeno sin quemar. No mueve ninguna pieza: sólo calienta el gas
y lo acelera.

| Métrica | Militar | Con postcombustión |
|---------|---------|--------------------|
| Empuje por motor | 88 kN | 147 kN (**+67 %**) |
| Consumo específico | 0,79 kg/(kgf·h) | 1,95 kg/(kgf·h) (**×2,5**) |

**Empuje ×1,67 a cambio de consumo ×2,5.** Es un intercambio pésimo en
eficiencia, y por eso sólo se usa para despegar, cruzar Mach 1 y combatir.

**Cálculo de autonomía en postcombustión:**

El consumo específico viene en la unidad tradicional de la aviación, kilos de
combustible por hora y por **kilopondio** de empuje. Un kilopondio (kgf) es el
peso de un kilogramo: 9,81 N. Para usarlo con el empuje en newtons hay que
dividir por 3600 (horas a segundos) **y por g**:

$$\dot m_f = T\cdot\text{TSFC} = 294\,000\ \text{N} \times \frac{1{,}95}{3600 \times 9{,}81}\ \frac{\text{kg}}{\text{N·s}} = 16{,}2\ \text{kg/s}$$

Con 10 300 kg de combustible: unos **640 segundos**, algo más de diez minutos a
plena potencia. En el simulador lo ves en la página 4 del panel, `CONSUMO`:
al meter postcombustión se multiplica por dos y medio.

> **La trampa del kilopondio.** Olvidar el factor g da 159 kg/s: diez veces
> de más, y los depósitos vacíos en un minuto. El simulador tuvo exactamente
> este error, y no se delató como un error de consumo: el avión llegaba seco
> a mitad de trayecto, perdía el empuje y desde la cabina parecía que tenía
> un tope de 600 km/h. Un error de unidades no lanza excepciones ni produce
> NaN; produce un avión que vuela, pero mal. La única defensa es comparar el
> resultado con la realidad: dos AL-41F1 a tope gastan del orden de
> 15-20 kg/s, no 160.

---

## 7.5 Inercia del motor

Un turbofán no responde al instante. El rotor pesa cientos de kilos y gira a
14 000 rpm: acelerarlo lleva tiempo.

Se modela como un sistema de primer orden:

$$\frac{dN}{dt} = \frac{N_{cmd} - N}{\tau}, \qquad \tau = 2{,}6\ \text{s}$$

Cuya solución discreta exacta es:

```python
self.spool += (throttle - self.spool) * (1.0 - math.exp(-dt / tau))
```

> **Por qué `1 - exp(-dt/τ)` y no `dt/τ`.** La forma exponencial es la
> solución exacta del sistema de primer orden para cualquier `dt`, y es
> **incondicionalmente estable**: aunque `dt` fuera enorme, el resultado se
> acerca al objetivo sin oscilar. La versión lineal `dt/τ` es la aproximación
> de Euler y se vuelve inestable si `dt > 2τ`. Cuesta lo mismo escribir la
> buena.

**Consecuencia práctica:** de ralentí a máximo hay ~8 segundos (3 constantes
de tiempo). En una aproximación fallida, esos 8 segundos son eternos. Por eso
en aproximación se mantiene el motor a régimen alto y se controla el descenso
con la resistencia (aerofrenos, tren, flaps): **la energía se gestiona con la
resistencia, no con el gas**, porque la resistencia responde al instante.

---

## 7.6 Calentamiento cinético

Segunda pregunta: ¿por qué no puede volar a Mach 3?

### Temperatura de remanso

Cuando el aire se frena contra el avión, toda su energía cinética se convierte
en energía interna: se calienta.

$$\boxed{\ T_t = T\left(1 + \frac{\gamma-1}{2}M^2\right) = T\left(1 + 0{,}2M^2\right)\ }$$

A 11 000 m (T = 216,65 K = −56,5 °C):

| Mach | T_t (K) | T_t (°C) | Comentario |
|------|---------|----------|------------|
| 0,8 | 244 | −29 | Nada |
| 1,0 | 260 | −13 | Nada |
| 1,5 | 314 | +41 | Templado |
| 2,0 | 390 | **+117** | El aluminio empieza a sufrir |
| 2,5 | 488 | +215 | Hace falta titanio |
| 3,0 | 606 | **+333** | Sólo titanio o acero |
| 3,2 | 660 | +387 | SR-71: fuselaje de titanio |

**A Mach 3, el aire que llega al morro está a 333 °C** aunque el aire ambiente
esté a −56 °C. El avión no se calienta por rozamiento con "algo": se calienta
porque **está comprimiendo aire a gran velocidad**, y comprimir un gas lo
calienta.

### El equilibrio térmico de la piel

La piel no llega a la temperatura de remanso: hay un factor de recuperación
(~0,89 en capa límite turbulenta) y además la piel **radía** calor al espacio.

$$m c_p \frac{dT_{piel}}{dt} = \underbrace{h\,(T_{rec} - T_{piel})}_{\text{convección}} - \underbrace{\varepsilon\sigma\left(T_{piel}^4 - T_\infty^4\right)}_{\text{radiación}}$$

La radiación va con **T⁴** (ley de Stefan-Boltzmann), así que se dispara
cuando la piel se calienta: es lo que acaba fijando el equilibrio.

```python
T_rec = atm.T * (1.0 + 0.2 * r * mach * mach)      # r = 0.89
h = 0.0287 * ... * V**0.8                           # convección turbulenta
q_conv = h * (T_rec - self.skin_temp)
q_rad = EMISSIVITY * SIGMA * (self.skin_temp**4 - atm.T**4)
self.skin_temp += (q_conv - q_rad) / (mass_area * CP_ALU) * dt
```

El coeficiente de convección va con $V^{0,8}$: correlación estándar para capa
límite turbulenta sobre placa plana (relación de Colburn).

### Por qué esto es un límite real

| Material | Temperatura máxima de servicio |
|----------|-------------------------------|
| Aluminio 2024 | ~150 °C (pierde resistencia rápido) |
| Titanio Ti-6Al-4V | ~400 °C |
| Acero inoxidable | ~600 °C |
| Compuestos de carbono | ~180 °C (resina epoxi) |

El Su-57 usa aluminio y compuestos en gran parte de su estructura, y su límite
está en `skin_temp_limit = 480 K` (207 °C). Ese límite se alcanza en torno a
**Mach 2,1-2,3**.

**Por eso el Su-57 no vuela a Mach 3, aunque tuviera empuje: se derretiría.**
El SR-71 podía porque era casi todo titanio, y aun así sus paneles estaban
diseñados con holguras para poder dilatarse en vuelo (goteaba combustible en
tierra).

Que la limitación de velocidad de un avión sea *térmica* y no *propulsiva* es
uno de los hechos más contraintuitivos de la aeronáutica, y el simulador
permite comprobarlo directamente.

---

## 7.7 Temperatura de gases de escape (EGT)

La EGT es el indicador de salud más importante de un motor: si se dispara,
las palas de la turbina se funden.

```python
egt_target = 320.0 + 900.0*core + 620.0*ab_spool + 0.35*(atm.T - 288.0)
self.egt += (egt_target - self.egt) * (1.0 - math.exp(-dt / 3.0))
```

- Ralentí: ~320 K (47 °C)
- Militar máximo: ~1 220 K (947 °C)
- Con postcombustión: ~1 840 K (1 567 °C)

El término `0.35*(atm.T - 288)` refleja que en un día caluroso el aire entra
más caliente y sale más caliente: en verano un motor alcanza su límite de EGT
antes de alcanzar su límite de empuje.

En la leyenda (página 4) la EGT se pone en rojo por encima de 1 300 °C.

---

## 7.8 Qué mirar en el simulador

Página **4 SISTEMAS**:

```
02 PROPULSION  AL-41F1  x2
   EMPUJE TOTAL            158.4 kN
   GAS  N1                    80 %   ████████████████░░░░
   POSTCOMBUSTION              0 %   ░░░░░░░░░░░░░░░░░░░░
   TEMP. DE GASES  EGT      1043 C
   CONSUMO                  4512 kg/h

04 TERMICA CINETICA
   TEMP. REMANSO DEL AIRE     47 C
   TEMP. REVESTIMIENTO        38 C   ███████░░░░░░░░░░░░░
   FLUJO DE CALOR            2.1 kW/m2
```

**Tres experimentos:**

1. **Inercia del motor.** Pon el gas a cero, espera, y súbelo a tope de golpe.
   Cronometra cuánto tarda `GAS N1` en llegar al 100 %. Deberían ser ~8 s.

2. **Efecto ram.** Acelera de Mach 0,8 a Mach 1,8 en horizontal, con gas fijo
   al 100 % sin postcombustión, y mira `EMPUJE TOTAL`. **Sube** aunque no
   toques el gas.

3. **Límite térmico.** Mantén Mach 2 durante un minuto y observa
   `TEMP. REVESTIMIENTO` subir hasta la zona ámbar. Empuja a Mach 2,3 y
   aparecerá la alerta `REVESTIMIENTO SOBRECALENTADO`.

---

**Anterior:** [Volumen 06 — Fuerzas ficticias](vol-06-fuerzas-ficticias.md)
**Siguiente:** [Volumen 08 — Fly-by-wire](vol-08-control-fly-by-wire.md)
