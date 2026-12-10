#!/usr/bin/env bash
# Compila y ejecuta el simulador.
#
#   ./compilar.sh              compila
#   ./compilar.sh volar        compila y vuela
#   ./compilar.sh pruebas      compila y pasa las pruebas de fisica
#   ./compilar.sh sonidos      renderiza el banco de escucha a test-results/sounds
#   ./compilar.sh final        compilacion de entrega llamada maz-simulator,
#                              con recursos al lado y su icono
#   ./compilar.sh limpiar      borra la carpeta de compilacion
#
# `set -e` no es una formalidad: sin el, un fallo de compilacion seguiria
# adelante y lanzaria el binario ANTERIOR, que es la peor forma de depurar
# (parece que el cambio no hizo nada, cuando en realidad no llego a compilar).
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DIR="$RAIZ/raylib"
BUILD="$DIR/build"
BUILD_FINAL="$DIR/build-final"
NOMBRE_FINAL="maz-simulator"
NUCLEOS="$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)"

verde() { printf '\033[32m%s\033[0m\n' "$*"; }
rojo()  { printf '\033[31m%s\033[0m\n' "$*"; }

comprobar_dependencias() {
    # CMake resuelve GLM y Eigen: busca en Homebrew, /usr/local, vcpkg o los
    # descarga con FetchContent. Aqui solo hace falta cmake.
    if ! command -v cmake >/dev/null; then
        rojo "Falta cmake"
        echo  "macOS: brew install cmake   Linux: sudo apt install cmake"
        exit 1
    fi
}

# Compilacion de entrega: PRODUCTION_BUILD deja las rutas de recursos
# relativas al ejecutable, y aqui se copian los recursos a su lado. En macOS
# se arma tambien el .app, porque el icono del Dock solo existe dentro de un
# bundle con su .icns: GLFW no puede ponerlo en tiempo de ejecucion.
final() {
    comprobar_dependencias
    verde "· Configurando entrega (${NUCLEOS} nucleos)"
    # En macOS la entrega es universal (Apple Silicon + Intel) salvo que se
    # pida lo contrario con UNIVERSAL=0; el minimo coincide con el Info.plist.
    local extra=()
    if [ "$(uname)" = "Darwin" ] && [ "${UNIVERSAL:-1}" = "1" ]; then
        extra=(-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0)
    fi
    cmake -S "$DIR" -B "$BUILD_FINAL" -DCMAKE_BUILD_TYPE=Release \
          -DPRODUCTION_BUILD=ON ${extra[@]+"${extra[@]}"} >/dev/null
    verde "· Compilando"
    cmake --build "$BUILD_FINAL" -j"$NUCLEOS" --target su57-sim

    verde "· Copiando recursos"
    # El binario de desarrollo se llama su57-sim; el entregable, maz-simulator.
    cp "$BUILD_FINAL/su57-sim" "$BUILD_FINAL/$NOMBRE_FINAL"
    rm -rf "$BUILD_FINAL/resources"
    cp -R "$DIR/resources" "$BUILD_FINAL/resources"

    empaquetar_macos
    verde "· Entrega: $BUILD_FINAL/$NOMBRE_FINAL"
}

empaquetar_macos() {
    [ "$(uname)" = "Darwin" ] || return 0
    local app="$BUILD_FINAL/$NOMBRE_FINAL.app"
    rm -rf "$app" "$BUILD_FINAL/su57-sim.app"
    mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
    cp "$BUILD_FINAL/$NOMBRE_FINAL" "$app/Contents/MacOS/"
    # Los recursos van junto al binario y no en Contents/Resources: asi la
    # misma carpeta sirve lanzada desde Finder y desde la terminal.
    cp -R "$BUILD_FINAL/resources" "$app/Contents/MacOS/resources"
    cp "$DIR/resources/ui/logo.icns" "$app/Contents/Resources/logo.icns"
    cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleName</key><string>maz-simulator</string>
	<key>CFBundleDisplayName</key><string>maz-simulator</string>
	<key>CFBundleIdentifier</key><string>maz.simulator</string>
	<key>CFBundleExecutable</key><string>maz-simulator</string>
	<key>CFBundleIconFile</key><string>logo.icns</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>1.0</string>
	<key>LSMinimumSystemVersion</key><string>11.0</string>
	<key>NSHighResolutionCapable</key><true/>
	<key>NSLocalNetworkUsageDescription</key>
	<string>El multijugador busca salas y se conecta con otros pilotos en tu red local.</string>
	<key>NSPrincipalClass</key><string>NSApplication</string>
	<key>NSSupportsAutomaticGraphicsSwitching</key><true/>
</dict>
</plist>
PLIST
    # Firma ad hoc: no es una notarizacion, pero sin firma el sistema trata
    # el binario como danado en Apple Silicon. Con un Developer ID propio:
    #   FIRMA="Developer ID Application: ..." ./compilar.sh final
    codesign --force --deep --sign "${FIRMA:--}" "$app" 2>/dev/null \
        && verde "· Firmado (${FIRMA:-ad hoc})" || rojo "· No se pudo firmar"
    # El zip conserva permisos y la firma; es lo que se reparte.
    ( cd "$BUILD_FINAL" && rm -f "$NOMBRE_FINAL-macos.zip" \
        && ditto -c -k --keepParent "$NOMBRE_FINAL.app" "$NOMBRE_FINAL-macos.zip" )
    verde "· Bundle: $app"
    echo  "  Si macOS lo marca como danado tras descargarlo: xattr -cr $NOMBRE_FINAL.app"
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
        cmake --build "$BUILD" -j"$NUCLEOS" --target physics_test toolchain_test sound_test net_test mp_test mandos_test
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
    final)   final ;;
    limpiar) rm -rf "$BUILD" "$BUILD_FINAL"; verde "· Borrado $BUILD y $BUILD_FINAL" ;;
    *)
        rojo "Orden desconocida: $1"
        echo "Usa: compilar | volar | pruebas | sonidos | final | limpiar"
        exit 1
        ;;
esac
