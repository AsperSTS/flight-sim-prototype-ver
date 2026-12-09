# Volumen 17 — Sonido: voz, motor y DSP

> Cómo está construido el audio del Su-57: diez capas de motor y aerodinámica
> sintetizadas, una cola de voz con prioridades tipo RI-65 y un catálogo de
> frases generado por el propio proyecto.
>
> **Estado:** P0 a P4 implementados, con voz bilingüe (ruso e inglés).
> Motor de diez capas, Rita con cola de prioridad, eventos, Doppler en cámara
> externa y banco de escucha en `test-results/sounds`. P5 es mezcla final y
> ajuste de oído.

---

## 17.1 Qué hay hoy

`raylib/src/sound/sound.hpp` define la interfaz completa y `sound.cpp` la deja
inerte. La llamada está comentada en `app/sim_loop.cpp`:

```cpp
//   sound.update(dyn.tel, controls.throttle, dyn.tel.ab);
```

Antes de este volumen no había `InitAudioDevice()` en `main.cpp` ni ningún
ajuste de volumen en `Config`. P0 ya abre el dispositivo y sintetiza el
núcleo, pero el resto de capas y la voz siguen pendientes.

Eso no era un problema de partida: la telemetría que el audio necesita ya
existía.

| Dato | Campo de `Telemetry` | Para qué |
|---|---|---|
| Régimen del motor | `spool` (0..1, sigue al gas con retardo) | tono y volumen del núcleo |
| Postcombustión | `ab` (0..1, retardo de 1,1 s) | disparo y rugido |
| Presión dinámica | `qbar` | viento, Doppler, buffeting |
| Ángulo de ataque | `alpha` | flujo separado, aullido |
| Factor de carga | `nz`, `n_total` | crujido estructural |
| Altitud sobre el suelo | `agl`, `vs` | avisos de terreno |
| Límites | `over_g`, `over_q`, `over_temp`, `stalled` | avisos de envolvente |
| Contacto | `on_ground`, `gear_load` | tren, rodaje |
| Combustible | `fuel`, `fuel_flow` | bingo |
| Avería | `crashed`, `crash_reason` | impacto |

La regla de dependencias de este proyecto se mantiene: `sound/` lee
`Telemetry` y no modifica nada. La física no se toca.

---

## 17.2 Revisión del documento de partida

### Lo que es correcto

- **RI-65 y Almaz-UP son sistemas reales y modulares.** El fabricante GZAS
  publica ambos como "sistemas modernizados de aviso sonoro": grabación y
  almacenamiento no volátil de mensajes, con **prioridad y urgencia asignadas
  a cada mensaje**. Eso es exactamente una cola con prioridad, no una lista de
  archivos sueltos. La idea de concatenar `[amenaza] + [dirección] +
  [elevación]` es fiel al funcionamiento.
- **El Su-57 no usa el SPO-15 Beryoza.** La suite de guerra electrónica es la
  **L402 Himalayas** (KNIRTI), con antenas propias y apoyo de los arreglos del
  N036 Byelka. El L150 Pastel es el RWR del Su-35. La progresión que describe
  el documento es correcta.
- **El motor de los primeros lotes es el AL-41F1 (Izdeliye 117)**, con el
  AL-51F1 como relevo. El aullido del Su-57 en MAKS es un fenómeno real y
  grabado.
- **El tratamiento de intercomunicador** (banda 300–3400 Hz, presencia cerca
  de 1,6 kHz, compresión fuerte, downsample ligero) es la receta estándar para
  simular un casco. Los números concretos son plausibles.
- **La crítica a estirar un solo archivo con pitch** es acertada: el pitch
  mueve los formantes y suena a cinta acelerada. Cuatro capas con parámetros
  distintos es la forma correcta.

### Lo que hay que corregir

| Afirmación | Problema | Corrección |
|---|---|---|
| "RI-65M" | No es una designación pública. GZAS vende "RI-65 y Almaz-UP modernizados". | Llamarlo RI-65 (modernizado). No inventar sufijo. |
| Que el Su-57 lleve Almaz-UP | No hay fuente que lo confirme. Los dos equipos se ofrecen para aviones y helicópteros. | En el código, el sistema se llama `rita` y la nota dice "RI-65 modernizado, arquitectura modular". |
| "Ракета" como aviso del RWR | El RI-65 no dice "ракета". | Los avisos reales de amenaza son **Облучение** (te están iluminando) y **Пуск** (lanzamiento). "Ракета" puede quedar como frase de doblaje, no como aviso del sistema. |
| "Пуск разрешён" | Es una autorización de un puesto de mando, no un aviso de a bordo. | Fuera del catálogo de Rita. Si se quiere, va como radio de misión. |
| "Сброс ловушек" | No es una locución estándar. | Sustituir por el clic del dispensador y, si acaso, "Ловушки". |
| "El aullido que ningún otro caza tiene" | Exagerado. | "Característico y muy grabado en el Su-57". |
| War Thunder Live y DCS como fuente de `.wav` | Los dos son contenido con derechos. Extraer y redistribuir archivos del juego es infracción de EULA y de copyright. | Solo uso privado, en carpeta local ignorada por git, nunca empaquetado. Ver 17.6. |
| UVR5 / Demucs para aislar el aullido | Son separadores de voz/canción. Un aullido tonal solapado con el motor no es una "voz": el modelo se lleva parte del tono o deja residuo. | Separar no sirve. O se graba, o se sintetiza. Ver 17.4. |

### Lo que falta en el documento

1. **Nada sobre el motor de audio del proyecto.** raylib no tiene filtros por
   fuente ni mezcla multinivel. Es la decisión técnica central y no está.
2. **Nada sobre concurrencia.** El audio corre en otro hilo; tocar el estado
   del simulador desde el callback es un fallo de datos, no un detalle.
3. **Nada sobre el modo por lotes.** `--segundos` corre sin ventana: no debe
   abrir dispositivo de audio.
4. **Nada sobre pruebas.** Un sistema de voz con prioridades se puede probar
   sin tarjeta de sonido, y debe probarse.

---

## 17.3 Decisión de arquitectura: un mezclador propio sobre `AudioStream`

### Por qué no basta `Sound` de raylib

`PlaySound` + `SetSoundPitch` + `SetSoundVolume` da para un juego de naves,
no para esto:

- no hay filtro por fuente (el LPF de cabina es obligatorio);
- no hay mezcla de capas con parámetros independientes;
- `SetSoundPitch` cambia también los formantes;
- una voz por `Sound`, sin cola de prioridad ni ducking;
- sin directividad ni Doppler.

### Por qué no FMOD (por ahora)

FMOD Studio haría exactamente lo que pide el documento, con parámetros,
snapshots y spatialización. Pero añade: dependencia binaria, licencia, un
proyecto `.fspro` y un paso de build de bancos. Para un simulador que hoy se
compila con `cmake` y nada más, es una hipoteca. Queda como opción si algún
día hay que producir contenido en serie; no como primer paso.

### Lo elegido: un `AudioStream` con callback y mezclador propio

```cpp
// sound.cpp, una sola vez
AudioStream stream = LoadAudioStream(48000, 32, 2);   // float, estéreo
SetAudioStreamCallback(stream, &SoundManager::callback, this);
PlayAudioStream(stream);
```

El callback pide bloques de 512 frames y los llena. Dentro:

```
                    ┌──────────────────────────────────────────┐
  Telemetry ───────►│ parámetros suavizados (one-pole, ~30 ms) │
  (hilo principal)  └───────────────┬──────────────────────────┘
                                    ▼
  ┌──────────┐  ┌──────────┐  ┌──────────┐  ┌──────────────┐
  │ NÚCLEO   │  │ AULLIDO  │  │ CHORRO   │  │ POSTCOMB.    │
  │ senos +  │  │ 2 senos  │  │ ruido    │  │ thump +      │
  │ ruido    │  │ + ruido  │  │ marrón   │  │ rugido       │
  └────┬─────┘  └────┬─────┘  └────┬─────┘  └──────┬───────┘
       │             │             │               │
       └─────────────┴──────┬──────┴───────────────┘
                            ▼
                   ┌─────────────────┐
                   │ filtro de cabina│  (solo vista COCKPIT)
                   │ LPF 800 Hz      │
                   └────────┬────────┘
                            ▼
   voz (muestras) ─────► MEZCLA ──► limitador ──► estéreo
   viento, avisos               (tanh suave)
```

Todo el estado que comparte el hilo principal con el callback va en
`std::atomic<float>` o en un buffer de comandos sin bloqueo. **El callback no
asigna memoria, no abre archivos y no toca `Telemetry`.**

Las muestras de voz se decodifican una vez con `LoadWave` +
`LoadWaveSamples` (float), se guardan en RAM y se reproducen desde el mismo
mezclador. Así la voz comparte filtro, ducking y limitador con el motor, que
es justo lo que hace que suene a una cabina y no a dos reproductores.

---

## 17.4 Las capas del motor

Todas las fórmulas usan `spool` (0..1) y `ab` (0..1) de la telemetría. Los
coeficientes son puntos de partida; se ajustan de oído con el panel de
depuración.

### Capa 1. Núcleo de turbina

Un turbofán no es un órgano de tres senos. Es **ruido con dos tonos encima**.
Repartir así la energía es lo que separa "motor" de "sintetizador", y es la
diferencia entre que suene a avión o a juguete.

```
rumble = ruido_marrón  → LP 260 Hz                    // cuerpo grave
roar   = ruido_rosa    → BP 500..950 Hz, Q 0.6        // el rugido
base   = 0.13 sin(2π f0 t) + 0.04 sin(4π f0 t + 0.7)  // rotación
whine  = 0.045 sin(2π fw t) + 0.012 sin(4π fw t + 1)  // compresor
       + textura de banda estrecha alrededor de fw
hiss   = ruido_blanco → HP 1.8 kHz, × spool²          // flujo

f0 = 42 + 78·spool         // 42..120 Hz
fw = 520 + 1300·spool      // 520..1820 Hz, silbido del compresor
```

Mezcla: `0.65·rumble + 0.9·roar·(0.3+0.7·spool) + base + whine + hiss`.

Sin la capa de rugido, el espectro queda con un hueco entre 200 y 2000 Hz: se
oye un zumbido grave y un pitido agudo, nada en medio. Eso fue exactamente el
primer intento, y sonaba horrible.

En vista de cabina, un **biquad** paso bajo (12 dB/octava) a 720 Hz sobre la
suma. La cúpula y el casco se comen todo lo que hay por encima; con un filtro
de un solo polo el motor suena a "avión de fuera" aunque estés dentro.

### Capa 2. El aullido

Es la capa que da identidad al aparato y la que hay que clavar.

```
f_howl = 900 + 520 * smoothstep(0.45, 0.80, spool)     // 900..1420 Hz
ventana = smoothstep(0.45, 0.52, spool) * (1 - smoothstep(0.78, 0.86, spool))
aullido = ventana * directividad * (0.55*sin(2π f t)
                                  + 0.45*sin(2π (f*1.013) t + 0.7))
```

Los dos senos desafinados un 1,3 % producen el batido lento que se oye en las
pasadas. Se les suma un 20 % de ruido de banda estrecha (pasa-banda alrededor
de `f_howl`, Q ≈ 12) para que no suene a sintetizador puro.

`directividad` depende de dónde esté la cámara respecto al eje del avión:

```
u = normalize(cam_pos - jet_pos)
directividad = 0.05 + 0.95 * clamp(dot(u, eje_avion), 0, 1)^1.5
```

Máximo delante y de costado, casi nulo detrás de las toberas. Es lo que hace
que orbitar el avión cambie el sonido en vez de solo el volumen.

Nota: el aullido sintetizado es la **base**. Si algún día se consigue una
grabación propia y limpia, se usa como capa de muestreo sumada a la síntesis,
no en su lugar: la síntesis sigue respondiendo a RPM y ángulo, la muestra solo
aporta textura.

### Capa 3. Chorro

Ruido marrón (integrado y normalizado) pasado por un LPF a 1,2 kHz.

```
ganancia = 0.15 + 0.85 * (qbar / 40000)^0.6
cono     = clamp(-dot(u, eje_avion), 0, 1)^2      // 1 detrás de la cola
ganancia *= 0.25 + 0.75 * cono
```

En cabina se atenúa a la mitad y se le quita el grave: el piloto oye el flujo,
no la estela.

### Capa 4. Postcombustión

Dos componentes:

- **Ignición (one-shot):** seno de 55 Hz con caída exponencial de 180 ms y un
  golpe de ruido filtrado. Se dispara al cruzar `ab > 0.15` con flanco.
- **Rugido (continuo):** ruido marrón con un pasa-banda a 300 Hz, saturado con
  `tanh(1.8 x)`, ganancia `ab^0.8`.

En cabina se añade un sub-bajo de 45 Hz y **buffeting**: ruido de banda baja
modulado por `|nz|` y `|alpha|`, para que el avión "tiemble" cuando tira G.

### Doppler y distancia (solo cámara externa)

```
f' = f * c / (c - v_radial)      // v_radial = dot(v_avion, u)
ganancia_distancia = 1 / (1 + (d/120)^2)
```

En cabina no hay Doppler: la fuente y el oyente se mueven juntos.

---

## 17.5 Rita: la voz como cola de prioridad

### Modelo

```cpp
enum class Prio { Info = 0, Caution = 1, Warning = 2, Critical = 3 };

struct Line {
    std::string id;       // "pull_up", "missile_left_low", ...
    Prio prio;
    float seconds;        // duración real del wav
    bool interruptible;
};

class Rita {
public:
    void say(const std::string& id, Prio p);
    void say_threat(const char* threat, int dir, int elev);  // concatena
    void update(double dt, bool voice_busy);
private:
    std::deque<Line> queue_;
    double cooldown_[N];
    double t_;
};
```

Reglas, que son las que hacen que suene al avión y no a un audiolibro:

1. **Una voz a la vez.** El mezclador avisa cuando termina.
2. **Prioridad estricta.** Si llega `Critical` mientras suena `Info`, se corta
   la informativa y entra la crítica.
3. **Nunca dos veces seguidas.** Cada `id` tiene un cooldown (3 s para
   warnings, 8 s para informativas) y no se repite si sigue sonando la misma
   condición.
4. **Cola acotada.** Máximo 3 frases pendientes; lo que sobra se descarta por
   la cola, no por la cabeza.
5. **Ducking.** Mientras habla, motor y viento bajan 6 dB con la rampa de
   ganancia del sintetizador (80 ms). Es lo que hace inteligible una voz
   sobre un turbofán.
6. **Silencio al arrancar.** Nada de avisos durante los primeros 2 s de vuelo.

### Gramática modular

```
[amenaza] + [dirección] + [elevación]
```

| Amenaza | Ruso | id | Prio |
|---|---|---|---|
| Iluminación radar | Облучение | `rwr_lock` | 2 |
| Lanzamiento | Пуск | `rwr_launch` | 3 |
| Ataque SAM | Атака ЗРК | `sam_attack` | 3 |

| Dirección | Ruso | id |
|---|---|---|
| Delante | Спереди | `dir_front` |
| Detrás | Сзади | `dir_rear` |
| Izquierda | Слева | `dir_left` |
| Derecha | Справа | `dir_right` |
| Arriba | Выше | `dir_high` |
| Abajo | Ниже | `dir_low` |

Con eso, `threat("rwr_launch", Critical, -1, -1)` produce tres archivos
encadenados con 60 ms de separación. No hacen falta 200 frases: hacen falta
unas 30 piezas.

### Catálogo de vuelo

El catálogo completo tiene **57 mensajes por idioma**. Los que tienen disparo
automático hoy:

| Aviso | Ruso | id | Disparo |
|---|---|---|---|
| Sube | Переведи в набор | `pull_up` | `agl` bajo y `vs` negativo |
| Altitud | Опасно, высота | `altitude` | suelo próximo |
| Ángulo de ataque | Предельный угол атаки | `over_aoa` | `stalled` |
| Sobrecarga | Предельная перегрузка | `over_g` | `over_g` |
| Velocidad máxima | Предельная скорость | `overspeed` | `over_q` |
| Alabeo | Крен налево / направо | `bank_left/right` | `|roll|` alto |
| Bingo | Рубеж возврата | `bingo` | 12 % de combustible |
| Combustible | Топливо тысяча пятьсот / тысяча / пятьсот | `fuel_1500/1000/500` | umbral, una vez |
| Combustible crítico | Аварийный остаток топлива | `fuel_emergency` | 300 kg |
| Sobrecalentamiento | Перегрев | `overheat` | `over_temp` |
| Tren | Проверь шасси | `gear_check` | tren arriba, bajo y lento |
| Altura de decisión | Высота принятия решения | `decision_height` | tren abajo y `agl` < 60 m |
| Tren bajado/subido | Шасси выпущены / убраны | `gear_down/up` | palanca de tren |
| Freno aéreo | Включено воздушное торможение | `speedbrake` | flanco de extensión |

Reservados (clip cargado, sin condición todavía): `terrain`, `stall`,
`collision`, `windshear`, `fire`, `fire_left/right`, `engine_left/right_fail`,
`surge`, `oil_pressure`, `hydraulic`, `generator`, `fuel_pump`,
`cabin_pressure`, `icing`, `check_oxygen`, `gear_warning`, `flaps`, `rwr_lock`,
`rwr_launch`, `sam_attack`, `attack`, `chaff`, `ecm`, `lock`,
`target_locked`, `launch_authorized`, `missile`, `gun`, `out_of_missiles`,
`out_of_ammo` y las seis direcciones.

La lista exacta del RI-65 real no es pública. Este catálogo cubre lo
verificable y lo plausible; los reservados están listos para conectarse en
cuanto la simulación exponga radar, IA o daños por motor.

El idioma se elige en **Ajustes, Audio, Voz de avisos**: ruso (original),
inglés o sin voz. Los dos bancos están en memoria y el cambio es instantáneo;
lo que estuviera sonando se corta y no se mezclan frases de dos idiomas.

### Por qué esto se puede probar sin audio

`Rita` no reproduce nada: decide **qué** debe sonar y **cuándo**. Se prueba
con un reloj falso y un `voice_busy` simulado:

- una crítica corta a una informativa;
- una informativa no corta a una advertencia;
- el cooldown impide repetir;
- la cola no crece sin límite.

Eso va en `tests/sound_tests.cpp` y no necesita `InitAudioDevice()`.

---

## 17.6 De dónde salen los sonidos (y qué es legal)

### Voz: generarla, no copiarla

La voz del RI-65 es una grabación femenina rusa, seca y sin emoción. Se
sintetiza, y así la licencia es del proyecto. El generador es
`tools/gen_rita.py`:

```bash
conda run -n py314 python tools/gen_rita.py
```

Motor: **Piper**, neural y local. No depende de la red una vez cacheado el
modelo.

| Idioma | Voz | Carpeta |
|---|---|---|
| Ruso | `ru_RU-irina-medium` | `resources/audio/rita/ru` |
| Inglés | `en_US-amy-medium` | `resources/audio/rita/en` |

Los modelos se guardan en `~/.cache/piper` y se descargan la primera vez
(63 MB cada uno). Después aplica esta cadena con ffmpeg:

```
silenceremove (inicio y final)
highpass=f=300
lowpass=f=3400
equalizer=f=1700:t=q:w=1.4:g=2.0
acompressor=threshold=-19dB:ratio=5:attack=5:release=70
loudnorm=I=-18:TP=-3:LRA=7
```

La primera versión usaba `say` (Milena) con 7:1 de compresión y 16 kHz. Sonaba
a robot de juguete. El problema no era el filtro: era la voz de concatenación
y el exceso de compresión.

Detalles que importan:

- `loudnorm` normaliza a −18 LUFS. Un catálogo normalizado a pico suena
  desparejo.
- Un pulso de 900 Hz, 120 ms, antes de las críticas: se genera en el mezclador,
  no en el archivo, para que no ocupe sitio ni se desincronice.
- Los dos idiomas se cargan a la vez. Cambiar de voz en Ajustes no lee del
  disco ni reinicia el audio: elige el otro banco.

Salida: `raylib/resources/audio/rita/<idioma>/*.wav`, mono, 48 kHz, 16 bits,
57 piezas por idioma, 10,2 MB los dos. Se versionan: son pocas y son propias.
El catálogo completo, con el orden de escucha, queda en
`test-results/sounds/CATALOGO.md`.

Nota práctica: `edge-tts` 7.3.1 devolvió `NoAudioReceived` al escribir este
volumen. El camino que funciona hoy es `say`; el de edge queda como respaldo.

### Motor: sintetizar primero

Las capas sintetizadas de 17.4 no necesitan ni un archivo. Eso permite tener el
sistema funcionando y ajustable antes de discutir muestras. Es la misma
decisión que el resto del proyecto: mundo procedural, malla procedural, cielo
procedural.

### Si se quiere una grabación real del aullido

Solo con material propio o con licencia explícita. Grabar en un show aéreo y
limpiar con un pasa-banda estrecho alrededor de 1–1,4 kHz funciona mejor que
UVR5, porque el aullido es tonal y los comentaristas no.

### Material de DCS o War Thunder

No se usa. El banco carga solo `raylib/resources/audio/rita`, con clips
propios. Si algún día se quiere probar material privado, que sea un cambio
explícito y local, nunca un archivo empaquetado ni un script que extraiga
contenido de un juego instalado.

---

## 17.7 Puntos de integración exactos

| Archivo | Cambio |
|---|---|
| `sound/sound.hpp` | Interfaz real: `init`, `shutdown`, `update`, `set_active`, eventos, volúmenes |
| `sound/sound.cpp` | Mezclador, stream y volúmenes |
| `sound/engine.cpp` | Síntesis de las diez capas |
| `sound/dsp.hpp` | one-pole, biquad, ruido rosa/marrón, tanh, suavizado (header-only) |
| `tools/render_sounds.cpp` | Banco de escucha: renderiza WAVs sin abrir el simulador |
| `sound/rita.hpp/.cpp` | Cola de prioridad y gramática modular |
| `tools/gen_rita.py` | Genera el catálogo de voz con `say` y ffmpeg |
| `app/sim_loop.hpp` | Miembro `SoundManager sound;` y `bool audio_ready` |
| `app/sim_loop.cpp` | `sound.update(...)` con el oído calculado desde la cámara; eventos en `step_once` |
| `main.cpp` | `InitAudioDevice()` tras `InitWindow`, `CloseAudioDevice()` antes de `CloseWindow`; **nunca** en modo `--segundos` |
| `app/config.hpp` | `double volume_master = 0.8; double volume_engine = 0.8; double volume_voice = 0.9; bool muted = false;` |
| `app/states.cpp` | Filas de volumen en Ajustes, con el mismo patrón `value`/`cycle` |
| `docs/README.md` | Fila de este volumen |

El orden de `shutdown` importa: primero se para el stream, después se cierra el
dispositivo. Al revés, el callback puede pedir datos a un dispositivo muerto.

---

## 17.8 Rendimiento y hilo de audio

- Frecuencia 48 kHz, bloque 512 frames (10,7 ms). Con diez capas y una voz, el
  coste por bloque es de microsegundos; no hay excusa para bajar la calidad.
- Ningún `new`, `malloc`, `std::string` ni `std::function` dentro del callback.
- Parámetros en `std::atomic<float>` con suavizado one-pole en el callback:
  un cambio de gas no debe producir un escalón audible.
- Los clips de voz viajan por un anillo SPSC de 64 comandos sin bloqueo. El
  hilo principal decide qué se dice; el de audio solo reproduce.
- Los eventos (`gun`, `launch`, `gear`, `touchdown`, `crash`) son contadores
  atómicos: no se pierden dos disparos del cañón en el mismo bloque.
- Si `IsAudioDeviceReady()` es falso, todo el módulo queda inerte, como hoy.
  El simulador debe volar igual sin tarjeta de sonido.

---

## 17.9 Fases

| Fase | Qué entra | Cómo se comprueba |
|---|---|---|
| **P0** | `InitAudioDevice`, mezclador, núcleo de turbina, volumen maestro | Se oye el motor subir y bajar con el gas. **Hecho.** |
| **P1** | Viento, chorro, buffeting, postcombustión con histéresis | Vuelo limpio y picado: el sonido sigue a la física. **Hecho.** |
| **P2** | `Rita` + 57 frases por idioma + ducking | Avisos de G, AoA, combustible y tren. **Hecho.** |
| **P3** | Aullido con directividad, Doppler en cámara externa | Orbitar el avión cambia el timbre. **Hecho.** |
| **P4** | RWR direccional, cañón, misil, tren, impacto | Combate completo. **Hecho.** |
| **P5** | Catálogo completo y mezcla final | Escucha A/B contra referencias |

Cada fase deja el simulador compilando y volando. Nada de una rama de audio de
tres semanas.

---

## 17.10 Cómo se juzga el resultado

No es "que suene bien". Es que comunique:

1. **Sin mirar el HUD**, el oído dice si el motor está al 60 % o al 95 %.
2. **Sin mirar el HUD**, el bufido avisa de la pérdida antes que la vibración.
3. Con casco, el motor suena apagado; en cámara externa, no.
4. La voz se entiende **por encima** del motor sin subir el volumen.
5. Dos avisos a la vez no se pisan: gana el crítico.
6. El aullido aparece y desaparece en la ventana de RPM, no en todo el rango.

Si algo de eso falla, el problema es de mezcla o de mapeo, no de archivos.
