#Requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$settings = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'private\settings.json') -Raw | ConvertFrom-Json
$python = Join-Path $projectRoot '.tools\venv\Scripts\python.exe'
$basePython = & $python -c 'import sys; print(sys._base_executable)'
$programs = @(
    @{ Name = 'GreenhouseLocalMQTT'; Program = (Join-Path $projectRoot '.tools\mosquitto\mosquitto.exe'); Protocol = 'TCP'; Port = 8883 },
    @{ Name = 'GreenhouseLocalNTP'; Program = $basePython; Protocol = 'UDP'; Port = 123 }
)
foreach ($program in $programs) {
    $rule = @{
        Name = $program.Name; Direction = 'Inbound'; Action = 'Allow'; Profile = 'Any'
        Program = $program.Program; Protocol = $program.Protocol; LocalPort = $program.Port
        LocalAddress = $settings.host; RemoteAddress = 'LocalSubnet'; Enabled = 'True'
    }
    if (Get-NetFirewallRule -Name $program.Name -ErrorAction SilentlyContinue) {
        Set-NetFirewallRule @rule | Out-Null
    } else {
        New-NetFirewallRule @rule -DisplayName $program.Name | Out-Null
    }
}
Write-Host "Allowed local subnet access to $($settings.host): TCP 8883, UDP 123."
