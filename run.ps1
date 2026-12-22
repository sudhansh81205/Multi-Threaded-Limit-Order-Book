param(
    [ValidateSet('Start', 'Stop', 'Status')]
    [string]$Action = 'Start',
    [ValidateRange(1, 65535)]
    [int]$Port = 8080,
    [switch]$Rebuild
)
$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$RuntimeDir = Join-Path $Root '.local'
$StateFile = Join-Path $RuntimeDir 'server.json'
$Executable = Join-Path $Root 'build\order_book_server.exe'
$Saved = $null
$OwnedProcess = $null
if (Test-Path -LiteralPath $StateFile) {
    $Saved = Get-Content -LiteralPath $StateFile -Raw | ConvertFrom-Json
    $Candidate = Get-Process -Id $Saved.pid -ErrorAction SilentlyContinue
    # Check identity and creation time before operating on a saved PID.
    if ($Candidate -and $Candidate.Path -eq $Executable -and
        $Candidate.StartTime.ToUniversalTime().Ticks.ToString() -eq $Saved.started) {
        $OwnedProcess = $Candidate
    }
}
if ($Action -eq 'Stop') {
    if ($OwnedProcess) {
        Stop-Process -Id $OwnedProcess.Id
        $OwnedProcess.WaitForExit()
        Write-Host 'Stopped the local order book server.'
    } else { Write-Host 'The local order book server is not running.' }
    if (Test-Path -LiteralPath $StateFile) { Remove-Item -LiteralPath $StateFile }
    return
}
if ($OwnedProcess) {
    $Url = "http://127.0.0.1:$($Saved.port)"
    $null = Invoke-RestMethod "$Url/api/state" -TimeoutSec 5
    Write-Host "Running: $Url (PID $($OwnedProcess.Id))"
    if ($Rebuild) { throw 'Stop the running server before rebuilding: .\run.ps1 -Action Stop' }
    return
}
if ($Action -eq 'Status') { Write-Host 'The local order book server is not running.'; return }
if (Get-NetTCPConnection -State Listen -LocalPort $Port -ErrorAction SilentlyContinue) {
    throw "Port $Port is already in use. Choose another port with -Port."
}
if ($Rebuild -or -not (Test-Path -LiteralPath $Executable)) {
    & (Join-Path $Root 'build.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    Push-Location $Root
    try {
        & (Join-Path $Root 'build\order_book_tests.exe')
        if ($LASTEXITCODE -ne 0) { throw 'Engine tests failed.' }
    } finally { Pop-Location }
}
New-Item -ItemType Directory -Force -Path $RuntimeDir | Out-Null
$ServerArgs = @('--port', $Port, '--web', ('"' + (Join-Path $Root 'web') + '"'),
    '--log', ('"' + (Join-Path $RuntimeDir 'trades.log') + '"'))
$ServerProcess = Start-Process -FilePath $Executable -ArgumentList $ServerArgs -WorkingDirectory $Root `
    -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $RuntimeDir 'server.stdout.log') `
    -RedirectStandardError (Join-Path $RuntimeDir 'server.stderr.log')
$Started = $ServerProcess.StartTime.ToUniversalTime().Ticks.ToString()
$Url = "http://127.0.0.1:$Port"
try {
    $Ready = $false
    for ($Attempt = 0; $Attempt -lt 100; $Attempt++) {
        if ($ServerProcess.HasExited) { throw 'Server exited; see .local/server.stderr.log.' }
        try {
            $null = Invoke-RestMethod "$Url/api/state" -TimeoutSec 1
            $Ready = $true
            break
        } catch { Start-Sleep -Milliseconds 100 }
    }
    if (-not $Ready) { throw 'Server did not become ready; see .local/server.stderr.log.' }
    @{ pid = $ServerProcess.Id; started = $Started; port = $Port } | ConvertTo-Json |
        Set-Content -LiteralPath $StateFile -Encoding UTF8
    Write-Host "Running: $Url (PID $($ServerProcess.Id))"
    Write-Host 'Stop: .\run.ps1 -Action Stop'
} catch {
    if (-not $ServerProcess.HasExited) { Stop-Process -Id $ServerProcess.Id }
    throw
}
