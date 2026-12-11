$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$pidPath = Join-Path $PSScriptRoot 'private\processes.json'
if (!(Test-Path -LiteralPath $pidPath)) { Write-Host 'Server is not running.'; return }
$processes = Get-Content -LiteralPath $pidPath -Raw | ConvertFrom-Json
foreach ($name in @('receiver', 'broker')) {
    $process = Get-CimInstance Win32_Process -Filter "ProcessId=$($processes.$name)"
    $expected = if ($name -eq 'broker') { Join-Path $projectRoot '.tools\mosquitto\mosquitto.exe' } else { Join-Path $projectRoot '.tools\venv\Scripts\python.exe' }
    if ($process -and $process.ExecutablePath -eq $expected) {
        if ($name -eq 'receiver') {
            Get-CimInstance Win32_Process -Filter "ParentProcessId=$($process.ProcessId)" |
                Where-Object { $_.CommandLine -like '*receiver.py*' } |
                ForEach-Object { Stop-Process -Id $_.ProcessId -ErrorAction SilentlyContinue }
        }
        Stop-Process -Id $process.ProcessId -ErrorAction SilentlyContinue
    }
}
Remove-Item -LiteralPath $pidPath
Write-Host 'Server stopped.'
