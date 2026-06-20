param(
    [switch]$Clean,
    [switch]$Test
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildDir = Join-Path $root "build"

if ($Clean -and (Test-Path -LiteralPath $buildDir)) {
    Remove-Item -LiteralPath $buildDir -Recurse -Force
}

New-Item -ItemType Directory -Path $buildDir -Force | Out-Null

$commonFlags = @(
    "-std=c11",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-Werror",
    "-I$root\include"
)

$coreSources = @(
    "$root\src\sensor.c",
    "$root\src\event_log.c",
    "$root\src\platform_monitor.c"
)

& gcc @commonFlags @coreSources "$root\src\main.c" `
    -o "$buildDir\mini_bmc_demo.exe"
if ($LASTEXITCODE -ne 0) {
    throw "Demo build failed with exit code $LASTEXITCODE"
}

if (Test-Path -LiteralPath "$root\tests\test_mini_bmc.c") {
    & gcc @commonFlags @coreSources "$root\tests\test_mini_bmc.c" `
        -o "$buildDir\test_mini_bmc.exe"
    if ($LASTEXITCODE -ne 0) {
        throw "Test build failed with exit code $LASTEXITCODE"
    }
}

Write-Host "Built: $buildDir\mini_bmc_demo.exe"

if ($Test) {
    if (-not (Test-Path -LiteralPath "$buildDir\test_mini_bmc.exe")) {
        throw "Test source has not been added yet."
    }

    & "$buildDir\test_mini_bmc.exe"
    if ($LASTEXITCODE -ne 0) {
        throw "Tests failed with exit code $LASTEXITCODE"
    }
}
