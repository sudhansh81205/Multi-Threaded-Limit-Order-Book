$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $Root "build"
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

# Locate a C++17 capable g++ (prefer WinLibs/MSYS2/mingw-w64 over legacy MinGW 6.3)
$Gxx = $null
$Candidates = @(
    (Get-Command g++ -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source -ErrorAction SilentlyContinue)
)
$WinLibs = Get-ChildItem -Path "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Filter "g++.exe" -Recurse -ErrorAction SilentlyContinue |
    Select-Object -ExpandProperty FullName
$Candidates = @($WinLibs) + $Candidates + @("C:\msys64\ucrt64\bin\g++.exe", "C:\msys64\mingw64\bin\g++.exe", "C:\mingw64\bin\g++.exe")

foreach ($cand in $Candidates) {
    if ($cand -and (Test-Path $cand)) {
        $ver = & $cand -dumpversion
        $major = [int]($ver.Split('.')[0])
        if ($major -ge 9) {
            $Gxx = $cand
            break
        }
    }
}

if (-not $Gxx) {
    Write-Error "No C++17-capable g++ (GCC 9+) found. Install WinLibs (BrechtSanders.WinLibs.POSIX.UCRT) or MSYS2."
    exit 1
}

Write-Host "Using compiler: $Gxx ($(& $Gxx -dumpversion))"

$CommonFlags = @("-std=c++17", "-O2", "-Wall", "-Wextra", "-pthread", "-static", "-static-libgcc", "-static-libstdc++", "-I$Root")
$CoreSources = @("$Root\Logger.cpp", "$Root\OrderBook.cpp", "$Root\MatchingEngine.cpp")

Write-Host "Building order_book_engine.exe..."
& $Gxx @CommonFlags @CoreSources "$Root\main.cpp" -o "$BuildDir\order_book_engine.exe"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building order_book_server.exe..."
& $Gxx @CommonFlags @CoreSources "$Root\Server.cpp" "$Root\server_main.cpp" -lws2_32 -o "$BuildDir\order_book_server.exe"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building order_book_tests.exe..."
& $Gxx @CommonFlags @CoreSources "$Root\tests\test_engine.cpp" -o "$BuildDir\order_book_tests.exe"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Build complete:"
Write-Host "  Engine: $BuildDir\order_book_engine.exe"
Write-Host "  Server: $BuildDir\order_book_server.exe"
Write-Host "  Tests : $BuildDir\order_book_tests.exe"
