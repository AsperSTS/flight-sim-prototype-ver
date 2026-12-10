# Compila y ejecuta el simulador en Windows.
#
#   .\compilar.ps1              compila
#   .\compilar.ps1 volar        compila y vuela
#   .\compilar.ps1 pruebas      compila y pasa las pruebas de fisica y sonido
#   .\compilar.ps1 limpiar      borra la carpeta de compilacion
#
# Requiere CMake 3.23 o superior. GLM y Eigen se buscan en vcpkg o se
# descargan solos con FetchContent.

param(
    [Parameter(Position = 0)]
    [string]$Target = "compilar",
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Rest
)

$ErrorActionPreference = "Stop"

$Root  = $PSScriptRoot
$Dir   = Join-Path $Root "raylib"
$Build = Join-Path $Dir "build"

function Invoke-Configure {
    cmake -S $Dir -B $Build -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

function Find-Binary {
    $exe = Get-ChildItem -Path $Build -Filter "su57-sim.exe" -Recurse -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
    if (-not $exe) { throw "No se encontro su57-sim.exe en $Build" }
    return $exe.FullName
}

switch ($Target) {
    "compilar" {
        Invoke-Configure
        cmake --build $Build --config Release --target su57-sim
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        Write-Host "Listo: $(Find-Binary)" -ForegroundColor Green
    }
    "volar" {
        Invoke-Configure
        cmake --build $Build --config Release --target su57-sim
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & (Find-Binary) @Rest
    }
    "pruebas" {
        Invoke-Configure
        cmake --build $Build --config Release --target physics_test toolchain_test sound_test
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        ctest --test-dir $Build -C Release --output-on-failure
    }
    "limpiar" {
        if (Test-Path $Build) { Remove-Item -Recurse -Force $Build }
        Write-Host "Borrado $Build" -ForegroundColor Green
    }
    default {
        Write-Host "Usa: compilar | volar | pruebas | limpiar"
        exit 1
    }
}
