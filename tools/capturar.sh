#!/usr/bin/env bash
# Capturas del simulador sin tener que estar delante.
#
#   ./tools/capturar.sh          todas
#   ./tools/capturar.sh 01 05    solo las que empiezan por esos numeros
#
# Cada corrida abre una ventana de 1280x720 y vuela unos segundos con el
# escenario pedido. En un Mac con pantalla Retina el PNG sale al doble de
# pixeles, que es como se ve el juego. 1440x900 es exactamente el alto del
# escritorio en algunos paneles y Cocoa lo recorta con una banda negra.
#
# Las coordenadas son las del SIMULADOR, no las del mundo procedural: el
# escenario esta desplazado para que el portaaviones quede frente a la costa
# (origen norte -109 250, este 0 con la semilla 1337). Los puntos salen de
# barrer el mundo generado y quedarse con el sitio mas representativo de cada
# clima; las coordenadas de aqui ya llevan ese desplazamiento aplicado.
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="$RAIZ/raylib/build/su57-sim"
SALIDA="$RAIZ/capturas"

if [ ! -x "$BIN" ]; then
    echo "Falta el binario. Compila antes: ./compilar.sh" >&2
    exit 1
fi
mkdir -p "$SALIDA"

# nombre|args
#
# Solo dos camaras: cabina (la vista con la que se vuela, con HUD y MFD) y
# persecucion (la silueta del avion sobre el terreno).
#
# Sin `--este`, el avion arranca en el corredor del este = 900 m, que es el
# unico que la linea de ordenes sabe colocar sin tocar codigo. Los nortes
# salen de barrer ese corredor: 55 km cordillera, 41 km estepa seca, 64 km
# bosque humedo, 84 km segunda cordillera, 26 km valle costero.
#
# El avion avanza ~1 km en los 4 s de vuelo: se arranca 1 km al sur del
# punto que se quiere fotografiar. Mas tiempo no conviene: pasados unos 9 s
# el HUD pierde el bloque de datos de arriba y la captura sale rota.
ESCENARIOS=(
"01-cabina-amanecer-cordillera|--norte 52500 --altitud 3400 --hora 7.4 --clima 1 --camara 0"
"02-cabina-mediodia-seco|--norte 39500 --altitud 700 --hora 12.5 --clima 2 --camara 0"
"03-cabina-atardecer-bosque|--norte 63000 --altitud 800 --hora 17.6 --clima 1 --camara 0"
"04-cabina-nieve-cumbre|--norte 52500 --altitud 2900 --hora 9.0 --clima 0 --camara 0"
"05-cabina-valle-costero|--norte 25500 --altitud 600 --hora 17.4 --clima 1 --camara 0"
"06-cabina-cordillera-alta|--norte 82500 --altitud 3400 --hora 10.0 --clima 1 --camara 0"
"07-cabina-panel|--norte 129000 --altitud 700 --hora 12.0 --camara 0 --pagina 2"
"08-cabina-noche|--norte 82500 --altitud 1500 --hora 22.5 --clima 0 --camara 0"
"09-cabina-tormenta|--norte 63000 --altitud 1800 --hora 15.0 --clima 4 --camara 0"
"10-cabina-lago|--norte 149000 --altitud 2600 --hora 11.0 --clima 0 --camara 0"
"11-persecucion-cordillera|--norte 52500 --altitud 3400 --hora 8.0 --camara 1"
"12-persecucion-noche|--norte 82500 --altitud 1500 --hora 21.5 --camara 1"
"13-cabina-f22|--norte 52500 --altitud 3400 --hora 8.0 --avion f22 --camara 0"
"14-ayuda|--norte 129000 --altitud 700 --hora 11.0 --pantalla ayuda"
"15-mapa|--norte 25500 --altitud 1200 --hora 11.0 --pantalla mapa"
"16-menu|--pantalla menu"
"17-ajustes|--pantalla ajustes"
"18-carga|--pantalla carga"
)

ANCHO=1280
ALTO=720
SEGUNDOS=4
SELECCION=("$@")

quiero() {
    [ ${#SELECCION[@]} -eq 0 ] && return 0
    for s in "${SELECCION[@]}"; do
        case "$1" in "$s"*) return 0 ;; esac
    done
    return 1
}

for fila in "${ESCENARIOS[@]}"; do
    nombre="${fila%%|*}"
    args="${fila#*|}"
    quiero "$nombre" || continue
    destino="$SALIDA/$nombre.png"
    printf '\033[32m·\033[0m %s\n' "$nombre"
    # shellcheck disable=SC2086
    # raylib::TakeScreenshot guarda en el directorio de trabajo con SOLO el
    # nombre del archivo, ignorando la carpeta de la ruta. Por eso se pide
    # "$nombre.png" y se mueve despues a capturas/. Ademas la corrida escribe
    # su57-ajustes.json al salir (p. ej. --avion f22 dejaba el F-22 elegido en
    # los ajustes del jugador), asi que se guarda una copia y se restaura.
    AJUSTES="$RAIZ/raylib/build/su57-ajustes.json"
    [ -f "$AJUSTES" ] && cp "$AJUSTES" "$AJUSTES.bak"
    ( cd "$RAIZ/raylib/build" && ./su57-sim --ancho "$ANCHO" --alto "$ALTO" --segundos "$SEGUNDOS" \
            --captura "$nombre.png" $args ) \
        >/dev/null 2>&1 || echo "  fallo $nombre" >&2
    [ -f "$AJUSTES.bak" ] && mv "$AJUSTES.bak" "$AJUSTES"
    if [ -f "$RAIZ/raylib/build/$nombre.png" ]; then
        mv "$RAIZ/raylib/build/$nombre.png" "$destino"
    else
        echo "  sin captura $nombre" >&2
    fi
done

echo "Capturas en $SALIDA"
ls -1 "$SALIDA"
