#!/usr/bin/env bash
# Compila y ejecuta el simulador.
#
#   ./compilar.sh              compila
#   ./compilar.sh volar        compila y vuela
#   ./compilar.sh pruebas      compila y pasa las pruebas de fisica
#   ./compilar.sh sonidos      renderiza el banco de escucha a test-results/sounds
#   ./compilar.sh limpiar      borra la carpeta de compilacion
#
# `set -e` no es una formalidad: sin el, un fallo de compilacion seguiria
# adelante y lanzaria el binario ANTERIOR, que es la peor forma de depurar
# (parece que el cambio no hizo nada, cuando en realidad no llego a compilar).
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DIR="$RAIZ/raylib"
BUILD="$DIR/build"
NUCLEOS="$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)"

verde() { printf '\033[32m%s\033[0m\n' "$*"; }
rojo()  { printf '\033[31m%s\033[0m\n' "$*"; }

comprobar_dependencias() {
    local faltan=()
    command -v cmake >/dev/null || faltan+=("cmake")
    [ -d /opt/homebrew/include/glm ] || [ -d /usr/local/include/glm ] \
        || faltan+=("glm")
    [ -d /opt/homebrew/include/eigen3 ] || [ -d /usr/local/include/eigen3 ] \
        || faltan+=("eigen")
    if [ ${#faltan[@]} -gt 0 ]; then
        rojo "Faltan dependencias: ${faltan[*]}"
        echo  "Instalalas con:  brew install ${faltan[*]}"
        exit 1
    fi
}

compilar() {
    comprobar_dependencias
    verde "· Configurando (${NUCLEOS} nucleos)"
    cmake -S "$DIR" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
    verde "· Compilando"
    cmake --build "$BUILD" -j"$NUCLEOS" --target su57-sim
    verde "· Listo:  $BUILD/su57-sim"
}

case "${1:-compilar}" in
    compilar) compilar ;;
    volar)    compilar; ( cd "$BUILD" && ./su57-sim "${@:2}" ) ;;
    pruebas)
        comprobar_dependencias
        cmake -S "$DIR" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
        cmake --build "$BUILD" -j"$NUCLEOS" --target physics_test toolchain_test sound_test
        ( cd "$BUILD" && ctest --output-on-failure )
        ;;
    sonidos)
        comprobar_dependencias
        cmake -S "$DIR" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
        cmake --build "$BUILD" -j"$NUCLEOS" --target sound_render
        mkdir -p "$RAIZ/test-results/sounds"
        ( cd "$RAIZ" && "$BUILD/sound_render" test-results/sounds )
        verde "· WAVs en $RAIZ/test-results/sounds"
        ;;
    limpiar) rm -rf "$BUILD"; verde "· Borrado $BUILD" ;;
    *)
        rojo "Orden desconocida: $1"
        echo "Usa: compilar | volar | pruebas | limpiar"
        exit 1
        ;;
esac
