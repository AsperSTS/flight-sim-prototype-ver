"""
Gestor de audio. DESACTIVADO por defecto.

Todo el codigo existe y esta cableado, pero `SOUND_ENABLED = False` hace
que ni siquiera se inicialice el mixer. Asi el simulador funciona sin un
solo archivo .wav y no lanza un error por ello. Para activarlo: pon los
archivos en `assets/sounds/` y cambia la constante a True.

--------------------------------------------------------------------------
FORMATO ESPERADO DE LOS ARCHIVOS
--------------------------------------------------------------------------
    Frecuencia de muestreo : 44 100 Hz
    Profundidad            : 16 bits con signo
    Canales                : MONO para todo lo posicional (el motor, las
                             armas), porque el paneo lo calcula el mixer.
                             Estereo solo para ambientes no posicionales.
    Contenedor             : WAV PCM sin comprimir

Los bucles (`engine_loop`, `afterburner_loop`, `wind_loop`) deben estar
RECORTADOS AL CRUCE POR CERO en ambos extremos. Si no, cada repeticion
produce un chasquido audible: el salto brusco de amplitud es un impulso, y
un impulso tiene todas las frecuencias.

Duraciones recomendadas:
    engine_loop.wav       2 - 4 s   ruido de turbina a regimen medio
    afterburner_loop.wav  2 - 4 s   rugido grave, mas energia en 40-120 Hz
    wind_loop.wav         3 - 6 s   ruido rosa filtrado
    gun_fire.wav          ~0.1 s    UN disparo; la cadencia la pone el codigo
    missile_launch.wav    1 - 2 s   silbido de eyeccion + encendido
"""

import os

# ==========================================================================
#  INTERRUPTOR PRINCIPAL
#  Cambialo a True cuando tengas los .wav en assets/sounds/
# ==========================================================================
SOUND_ENABLED = False

# Parametros del mixer. buffer=512 da ~12 ms de latencia a 44.1 kHz, que es
# lo maximo tolerable para que el canon suene sincronizado con el fogonazo.
SAMPLE_RATE = 44100
BIT_DEPTH = -16          # negativo = con signo, como espera pygame.mixer
CHANNELS = 2             # salida estereo (las fuentes pueden ser mono)
BUFFER = 512

ASSET_DIR = os.path.join("assets", "sounds")

SOUNDS = {
    "engine": "engine_loop.wav",
    "afterburner": "afterburner_loop.wav",
    "gun": "gun_fire.wav",
    "missile": "missile_launch.wav",
    "wind": "wind_loop.wav",
}


class SoundManager:
    """Fachada de audio. Con SOUND_ENABLED=False todos los metodos son no-op.

    El diseno importante: NADA del resto del simulador necesita saber si el
    sonido esta activo. Se llama a `update()` y a `fire_gun()` siempre, y
    esta clase decide si hace algo. Asi no hay `if sonido:` esparcidos por
    el codigo de vuelo.
    """

    def __init__(self, asset_dir: str = ASSET_DIR):
        self.asset_dir = asset_dir
        self.ready = False
        self.sounds = {}
        self.channels = {}
        self.master = 0.8
        self.missing = []

        if not SOUND_ENABLED:
            return

        try:
            import pygame
            pygame.mixer.pre_init(SAMPLE_RATE, BIT_DEPTH, CHANNELS, BUFFER)
            pygame.mixer.init()
            pygame.mixer.set_num_channels(16)
            self._load(pygame)
            self.ready = True
        except Exception as exc:                     # noqa: BLE001
            # Un fallo de audio JAMAS debe tumbar el simulador
            print(f"[sonido] desactivado: {exc}")
            self.ready = False

    # ------------------------------------------------------------------
    def _load(self, pygame):
        for key, fname in SOUNDS.items():
            path = os.path.join(self.asset_dir, fname)
            if not os.path.exists(path):
                self.missing.append(fname)
                continue
            try:
                self.sounds[key] = pygame.mixer.Sound(path)
            except Exception as exc:                 # noqa: BLE001
                print(f"[sonido] no se pudo cargar {fname}: {exc}")
        if self.missing:
            print(f"[sonido] faltan: {', '.join(self.missing)}")

    # ------------------------------------------------------------------
    def start_loops(self):
        """Arranca los bucles continuos (motor y viento) en silencio."""
        if not (SOUND_ENABLED and self.ready):
            return
        import pygame
        for key, ch_id in (("engine", 0), ("afterburner", 1), ("wind", 2)):
            snd = self.sounds.get(key)
            if snd is None:
                continue
            ch = pygame.mixer.Channel(ch_id)
            ch.play(snd, loops=-1)
            ch.set_volume(0.0)
            self.channels[key] = ch

    # ------------------------------------------------------------------
    def update(self, tel, controls):
        """Modula los bucles con la telemetria real.

        Que suena y por que:
          - MOTOR: el volumen sigue al regimen del compresor (`spool`), y el
            tono subiria con las rpm (pygame.mixer no permite cambiar el
            tono en vivo; con un mezclador propio se haria remuestreando).
          - POSTQUEMADOR: capa aparte que entra con `ab`. Sumar dos capas es
            lo que hace un motor de audio de verdad, en vez de cambiar de
            archivo y producir un salto.
          - VIENTO: crece con la PRESION DINAMICA, no con la velocidad. El
            ruido aerodinamico es energia por unidad de area, y esa es
            justo la definicion de q = 1/2 rho V^2. Por eso a 10 km de
            altura, a la misma velocidad verdadera, se oye mucho menos.
        """
        if not (SOUND_ENABLED and self.ready):
            return
        eng = self.channels.get("engine")
        if eng is not None:
            eng.set_volume(self.master * min(0.25 + 0.75 * tel.spool, 1.0))
        ab = self.channels.get("afterburner")
        if ab is not None:
            ab.set_volume(self.master * tel.ab)
        wind = self.channels.get("wind")
        if wind is not None:
            q_norm = min(tel.qbar / 40000.0, 1.0)
            wind.set_volume(self.master * 0.9 * q_norm)

    # ------------------------------------------------------------------
    def fire_gun(self):
        self._one_shot("gun", volume=0.7)

    def launch_missile(self):
        self._one_shot("missile", volume=0.9)

    def _one_shot(self, key, volume=1.0):
        if not (SOUND_ENABLED and self.ready):
            return
        snd = self.sounds.get(key)
        if snd is None:
            return
        snd.set_volume(self.master * volume)
        snd.play()

    # ------------------------------------------------------------------
    def stop(self):
        if not (SOUND_ENABLED and self.ready):
            return
        import pygame
        pygame.mixer.stop()

    def status(self) -> str:
        if not SOUND_ENABLED:
            return "DESACTIVADO"
        if not self.ready:
            return "ERROR DE MIXER"
        if self.missing:
            return f"FALTAN {len(self.missing)} ARCHIVOS"
        return "ACTIVO"
