# Compila y ejecuta el simulador en Windows.
#
#   .\compilar.ps1              compila
#   .\compilar.ps1 volar        compila y vuela
#   .\compilar.ps1 pruebas      compila y pasa las pruebas (fisica, sonido, red)
#   .\compilar.ps1 sonidos      renderiza el banco de escucha a test-results\sounds
#   .\compilar.ps1 final        compilacion de entrega (maz-simulator.exe con
#                               los recursos al lado)
#   .\compilar.ps1 limpiar      borra las carpetas de compilacion
#
# Requiere CMake 3.23 o superior y un compilador de C++:
#   - Visual Studio 2022 (Build Tools basta) con la carga de trabajo
#     "Desarrollo para el escritorio con C++", o
#   - LLVM/clang-cl sobre el mismo SDK de Windows.
#
# GLM y Eigen se buscan en vcpkg o se descargan solos con FetchContent, que
# necesita git en el PATH. Si no hay ninguno de los dos, la configuracion se
# para y lo dice; no compila a medias.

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
$BuildFinal = Join-Path $Dir "build-final"
$NombreFinal = "maz-simulator"

function Invoke-Configure([string]$OutDir, [string]$Production = "OFF") {
    cmake -S $Dir -B $OutDir -DPRODUCTION_BUILD=$Production
    if ($LASTEXITCODE -ne 0) { throw "fallo la configuracion de CMake" }
}

function Invoke-Build([string]$OutDir, [string[]]$Targets) {
    $jobs = [Environment]::ProcessorCount
    foreach ($t in $Targets) {
        cmake --build $OutDir --config Release --target $t -j $jobs
        if ($LASTEXITCODE -ne 0) { throw "fallo la compilacion de $t" }
    }
}

function Find-Binary([string]$OutDir, [string]$Name = "su57-sim.exe") {
    $exe = Get-ChildItem -Path $OutDir -Filter $Name -Recurse -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
    if (-not $exe) { throw "No se encontro $Name en $OutDir" }
    return $exe.FullName
}

switch ($Target) {
    "compilar" {
        Invoke-Configure $Build
        Invoke-Build $Build @("su57-sim")
        Write-Host "Listo: $(Find-Binary $Build)" -ForegroundColor Green
    }
    "volar" {
        Invoke-Configure $Build
        Invoke-Build $Build @("su57-sim")
        & (Find-Binary $Build) @Rest
    }
    "pruebas" {
        Invoke-Configure $Build
        Invoke-Build $Build @("physics_test", "toolchain_test", "sound_test", "net_test", "mp_test")
        ctest --test-dir $Build -C Release --output-on-failure
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    "sonidos" {
        Invoke-Configure $Build
        Invoke-Build $Build @("sound_render")
        $out = Join-Path $Root "test-results\sounds"
        New-Item -ItemType Directory -Force -Path $out | Out-Null
        & (Find-Binary $Build "sound_render.exe") $out
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        Write-Host "WAVs en $out" -ForegroundColor Green
    }
    "final" {
        Invoke-Configure $BuildFinal "ON"
        Invoke-Build $BuildFinal @("su57-sim")
        $exe = Find-Binary $BuildFinal
        $dest = Join-Path $BuildFinal "$NombreFinal.exe"
        Copy-Item $exe $dest -Force
        $res = Join-Path $BuildFinal "resources"
        if (Test-Path $res) { Remove-Item $res -Recurse -Force }
        Copy-Item (Join-Path $Dir "resources") $res -Recurse
        Write-Host "Entrega: $dest" -ForegroundColor Green
    }
    "limpiar" {
        foreach ($d in @($Build, $BuildFinal)) {
            if (Test-Path $d) { Remove-Item $d -Recurse -Force }
        }
        Write-Host "Borrado $Build y $BuildFinal" -ForegroundColor Green
    }
    default {
        Write-Host "Usa: compilar | volar | pruebas | sonidos | final | limpiar"
        exit 1
    }
}
