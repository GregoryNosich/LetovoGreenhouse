$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$private = Join-Path $PSScriptRoot 'private'
$settings = Get-Content -LiteralPath (Join-Path $private 'settings.json') -Raw | ConvertFrom-Json
$brokerPath = Join-Path $projectRoot '.tools\mosquitto\mosquitto.exe'
$pythonPath = Join-Path $projectRoot '.tools\venv\Scripts\python.exe'
$receiverPath = Join-Path $PSScriptRoot 'receiver.py'
$pidPath = Join-Path $private 'processes.json'
if (Test-Path -LiteralPath $pidPath) {
    $old = Get-Content -LiteralPath $pidPath -Raw | ConvertFrom-Json
    if (Get-Process -Id $old.broker -ErrorAction SilentlyContinue) {
        throw 'Server is already running. Use server\stop.ps1 first.'
    }
}
$broker = Start-Process -FilePath $brokerPath -ArgumentList @('-c', 'private/mosquitto.conf') -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $PSScriptRoot 'broker.log') -RedirectStandardError (Join-Path $PSScriptRoot 'broker-error.log')
Start-Sleep -Milliseconds 500
if ($broker.HasExited) { throw "Mosquitto failed. Check server\broker-error.log" }
try {
    $receiver = Start-Process -FilePath $pythonPath -ArgumentList @('-u', "`"$receiverPath`"") -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $PSScriptRoot 'receiver.log') -RedirectStandardError (Join-Path $PSScriptRoot 'receiver-error.log')
} catch {
    Stop-Process -Id $broker.Id
    throw
}
@{ broker = $broker.Id; receiver = $receiver.Id } | ConvertTo-Json | Set-Content -LiteralPath $pidPath -Encoding ASCII
Write-Host "Server started: $($settings.host):$($settings.port). Logs: server\receiver.log"
