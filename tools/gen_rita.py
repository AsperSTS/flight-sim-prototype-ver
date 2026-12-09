#!/usr/bin/env python3
# Genera el catalogo completo de voz de Rita (RI-65) en ruso y en ingles.
#
#   conda run -n py314 python tools/gen_rita.py [--lang ru|en|all]
#
# Escribe en raylib/resources/audio/rita/<idioma>/, mono, 48 kHz, 16 bits.
# Tambien deja demos y un indice en test-results/sounds.
#
# Motor: Piper (neural, local). Voces:
#   ru  ru_RU-irina-medium
#   en  en_US-amy-medium
# Los modelos se cachean en ~/.cache/piper y se descargan solos la primera
# vez. La lista exacta de mensajes del RI-65 real no es publica: este catalogo
# cubre envolvente, motor, combustible, tren, guerra electronica, armas y
# sistemas con frases verificables. Ver docs/vol-17-sonido.md.

import argparse
import array
import math
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import wave

# id -> texto. Los ids son el contrato con sound/rita.cpp y con el banco de
# voz: si se cambia uno, hay que cambiarlo en los dos idiomas.
CATALOGO = {
    "ru": {
        # Envolvente y vuelo
        "pull_up": "Переведи в набор",
        "altitude": "Опасно, высота",
        "terrain": "Опасно, земля",
        "over_aoa": "Предельный угол атаки",
        "stall": "Сваливание",
        "over_g": "Предельная перегрузка",
        "overspeed": "Предельная скорость",
        "collision": "Опасное сближение",
        "bank_left": "Крен налево",
        "bank_right": "Крен направо",
        "decision_height": "Высота принятия решения",
        "windshear": "Сдвиг ветра",
        # Motor y sistemas
        "fire": "Пожар",
        "fire_left": "Пожар левого двигателя",
        "fire_right": "Пожар правого двигателя",
        "engine_left_fail": "Отказ левого двигателя",
        "engine_right_fail": "Отказ правого двигателя",
        "surge": "Помпаж",
        "overheat": "Перегрев",
        "oil_pressure": "Падение давления масла",
        "hydraulic": "Отказ гидросистемы",
        "generator": "Отказ генератора",
        "fuel_pump": "Отказ топливного насоса",
        "cabin_pressure": "Разгерметизация",
        "icing": "Обледенение",
        "check_oxygen": "Проверь кислород",
        # Combustible
        "bingo": "Рубеж возврата",
        "fuel_1500": "Топливо тысяча пятьсот",
        "fuel_1000": "Топливо тысяча",
        "fuel_500": "Топливо пятьсот",
        "fuel_emergency": "Аварийный остаток топлива",
        "check_fuel": "Проверь запас топлива",
        # Tren y mecanizacion
        "gear_check": "Проверь шасси",
        "gear_warning": "Шасси не выпущены",
        "gear_down": "Шасси выпущены",
        "gear_up": "Шасси убраны",
        "speedbrake": "Включено воздушное торможение",
        "flaps": "Закрылки выпущены",
        # Guerra electronica
        "rwr_lock": "Облучение",
        "rwr_launch": "Пуск",
        "sam_attack": "Атака ЗРК",
        "attack": "Атака",
        "chaff": "Ловушки",
        "ecm": "Активная помеха",
        # Armas
        "lock": "Захват",
        "target_locked": "Цель захвачена",
        "launch_authorized": "Пуск разрешён",
        "missile": "Ракета",
        "gun": "Огонь",
        "out_of_missiles": "Нет ракет",
        "out_of_ammo": "Нет боеприпаса",
        # Direccion
        "dir_front": "Спереди",
        "dir_rear": "Сзади",
        "dir_left": "Слева",
        "dir_right": "Справа",
        "dir_high": "Выше",
        "dir_low": "Ниже",
    },
    "en": {
        "pull_up": "Pull up",
        "altitude": "Danger, altitude",
        "terrain": "Danger, terrain",
        "over_aoa": "Angle of attack",
        "stall": "Stall",
        "over_g": "Over G",
        "overspeed": "Overspeed",
        "collision": "Collision warning",
        "bank_left": "Bank left",
        "bank_right": "Bank right",
        "decision_height": "Decision altitude",
        "windshear": "Windshear",
        "fire": "Fire",
        "fire_left": "Left engine fire",
        "fire_right": "Right engine fire",
        "engine_left_fail": "Left engine failure",
        "engine_right_fail": "Right engine failure",
        "surge": "Compressor surge",
        "overheat": "Overheat",
        "oil_pressure": "Oil pressure",
        "hydraulic": "Hydraulic failure",
        "generator": "Generator failure",
        "fuel_pump": "Fuel pump failure",
        "cabin_pressure": "Cabin pressure",
        "icing": "Icing",
        "check_oxygen": "Check oxygen",
        "bingo": "Bingo fuel",
        "fuel_1500": "Fuel fifteen hundred",
        "fuel_1000": "Fuel one thousand",
        "fuel_500": "Fuel five hundred",
        "fuel_emergency": "Emergency fuel",
        "check_fuel": "Check fuel",
        "gear_check": "Check gear",
        "gear_warning": "Gear not down",
        "gear_down": "Gear down",
        "gear_up": "Gear up",
        "speedbrake": "Speedbrake on",
        "flaps": "Flaps down",
        "rwr_lock": "Radar lock",
        "rwr_launch": "Missile launch",
        "sam_attack": "SAM launch",
        "attack": "Attack",
        "chaff": "Chaff, flare",
        "ecm": "Active jamming",
        "lock": "Lock",
        "target_locked": "Target locked",
        "launch_authorized": "Launch authorized",
        "missile": "Missile",
        "gun": "Fire",
        "out_of_missiles": "No missiles",
        "out_of_ammo": "Out of ammo",
        "dir_front": "Ahead",
        "dir_rear": "Behind",
        "dir_left": "Left",
        "dir_right": "Right",
        "dir_high": "High",
        "dir_low": "Low",
    },
}

MODELOS = {
    "ru": (
        "ru_RU-irina-medium.onnx",
        "https://huggingface.co/rhasspy/piper-voices/resolve/main/"
        "ru/ru_RU/irina/medium/",
    ),
    "en": (
        "en_US-amy-medium.onnx",
        "https://huggingface.co/rhasspy/piper-voices/resolve/main/"
        "en/en_US/amy/medium/",
    ),
}

# Cadena de casco: 300-3400 Hz, presencia moderada, compresion 5:1 y
# normalizacion a -18 LUFS. La primera version usaba 7:1 y 16 kHz y sonaba a
# robot de juguete.
CADENA = (
    "silenceremove=start_periods=1:start_duration=0.01:start_threshold=-45dB,"
    "areverse,"
    "silenceremove=start_periods=1:start_duration=0.05:start_threshold=-45dB,"
    "areverse,"
    "highpass=f=300,"
    "lowpass=f=3400,"
    "equalizer=f=1700:t=q:w=1.4:g=2.0,"
    "acompressor=threshold=-19dB:ratio=5:attack=5:release=70,"
    "loudnorm=I=-18:TP=-3:LRA=7"
)

SR = 48000


def modelo(lang: str, carpeta: str) -> str:
    nombre, base = MODELOS[lang]
    ruta = os.path.join(carpeta, nombre)
    if not os.path.exists(ruta):
        os.makedirs(carpeta, exist_ok=True)
        for sufijo in ("", ".json"):
            destino = ruta + sufijo
            if os.path.exists(destino):
                continue
            print(f"  bajando {nombre}{sufijo} ...")
            urllib.request.urlretrieve(base + nombre + sufijo, destino)
    return ruta


def sintetizar(texto: str, modelo_onnx: str, destino: str) -> None:
    cmd = [
        sys.executable, "-m", "piper",
        "-m", modelo_onnx,
        "-f", destino,
        "--length-scale", "0.95",   # 5 % mas rapido: locucion militar
        "--noise-scale", "0.667",
        "--noise-w-scale", "0.8",
    ]
    subprocess.run(cmd, input=texto.encode("utf-8"), check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def procesar(origen: str, destino: str) -> None:
    subprocess.run(
        ["ffmpeg", "-y", "-i", origen,
         "-af", CADENA, "-ar", str(SR), "-ac", "1",
         "-c:a", "pcm_s16le", destino],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )


# --------------------------------------------------------------------------
def leer_wav(ruta: str) -> array.array:
    with wave.open(ruta, "rb") as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 2:
            raise ValueError(f"{ruta}: se esperaba mono 16 bits")
        datos = array.array("h")
        datos.frombytes(w.readframes(w.getnframes()))
        return datos


def silencio(segundos: float) -> array.array:
    return array.array("h", [0]) * int(SR * segundos)


def escribir(destino: str, datos: array.array) -> None:
    with wave.open(destino, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(datos.tobytes())


def pulso_critico() -> array.array:
    n = int(SR * 0.12)
    fade = int(SR * 0.005)
    datos = array.array("h", [0]) * n
    for i in range(n):
        env = min(1.0, i / fade, (n - 1 - i) / fade)
        datos[i] = int(0.25 * 32767 * env * math.sin(2 * math.pi * 900 * i / SR))
    return datos


def demo_corto(carpeta: str, destino: str) -> None:
    secuencia = [
        ("pull_up", True, 0.15),
        ("over_g", False, 0.15),
        ("rwr_launch", True, 0.06),
        ("dir_left", False, 0.06),
        ("dir_low", False, 0.25),
        ("altitude", False, 0.15),
        ("bingo", False, 0.0),
    ]
    salida = array.array("h")
    for ident, critico, hueco in secuencia:
        if critico:
            salida.extend(pulso_critico())
        salida.extend(leer_wav(os.path.join(carpeta, ident + ".wav")))
        if hueco:
            salida.extend(silencio(hueco))
    escribir(destino, salida)
    print(f"  demo -> {destino}")


def demo_completo(carpeta: str, destino: str, orden: list) -> None:
    salida = array.array("h")
    for ident in orden:
        salida.extend(leer_wav(os.path.join(carpeta, ident + ".wav")))
        salida.extend(silencio(0.25))
    escribir(destino, salida)
    print(f"  catalogo -> {destino}")


def indice(destino: str) -> None:
    lineas = [
        "# Catalogo de voz de Rita",
        "",
        "Generado por `tools/gen_rita.py`. Mismo orden en ruso y en ingles:",
        "cada numero corresponde al clip `NN` de `12_catalogo_ru.wav` y",
        "`13_catalogo_en.wav`.",
        "",
        "| # | id | Ruso | Ingles |",
        "|---|---|---|---|",
    ]
    for i, ident in enumerate(CATALOGO["ru"], 1):
        lineas.append(f"| {i} | `{ident}` | {CATALOGO['ru'][ident]} | "
                      f"{CATALOGO['en'][ident]} |")
    with open(destino, "w", encoding="utf-8") as f:
        f.write("\n".join(lineas) + "\n")
    print(f"  indice -> {destino}")


# --------------------------------------------------------------------------
def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("salida", nargs="?",
                    default=os.path.join("raylib", "resources", "audio", "rita"))
    ap.add_argument("--lang", choices=["ru", "en", "all"], default="all")
    ap.add_argument("--model-dir",
                    default=os.path.join(os.path.expanduser("~"), ".cache", "piper"))
    args = ap.parse_args()

    if shutil.which("ffmpeg") is None:
        print("Falta ffmpeg. Instalalo con: brew install ffmpeg", file=sys.stderr)
        return 1
    try:
        import piper  # noqa: F401
    except ImportError:
        print("Falta piper-tts en el entorno. Ver docs/vol-17-sonido.md.",
              file=sys.stderr)
        return 1

    idiomas = ["ru", "en"] if args.lang == "all" else [args.lang]
    fallos = 0
    for lang in idiomas:
        model = modelo(lang, args.model_dir)
        outdir = os.path.join(args.salida, lang)
        os.makedirs(outdir, exist_ok=True)
        print(f"[{lang}] {len(CATALOGO[lang])} frases -> {outdir}")
        with tempfile.TemporaryDirectory() as tmp:
            for i, (ident, texto) in enumerate(CATALOGO[lang].items(), 1):
                crudo = os.path.join(tmp, ident + ".wav")
                wav = os.path.join(outdir, ident + ".wav")
                try:
                    sintetizar(texto, model, crudo)
                    procesar(crudo, wav)
                    print(f"  [{i:2d}/{len(CATALOGO[lang])}] {ident:18s} {texto}")
                except subprocess.CalledProcessError as e:
                    fallos += 1
                    print(f"  [FALLO] {ident}: {e}", file=sys.stderr)

    if fallos:
        print(f"{fallos} frases fallaron", file=sys.stderr)
        return 2

    # Demos e indice para escuchar todo sin abrir el simulador.
    try:
        demo_dir = os.path.join("test-results", "sounds")
        os.makedirs(demo_dir, exist_ok=True)
        orden = list(CATALOGO["ru"].keys())
        for lang, corto, completo in (
                ("ru", "10_rita_demo.wav", "12_catalogo_ru.wav"),
                ("en", "11_rita_demo_en.wav", "13_catalogo_en.wav")):
            carpeta = os.path.join(args.salida, lang)
            if os.path.isdir(carpeta):
                demo_corto(carpeta, os.path.join(demo_dir, corto))
                demo_completo(carpeta, os.path.join(demo_dir, completo), orden)
        indice(os.path.join(demo_dir, "CATALOGO.md"))
    except Exception as e:  # noqa: BLE001 - las demos no deben romper el banco
        print(f"  demos omitidas: {e}", file=sys.stderr)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
