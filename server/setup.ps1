param([string]$ServerIP = '')
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$tools = Join-Path $projectRoot '.tools'
$private = Join-Path $PSScriptRoot 'private'
New-Item -ItemType Directory -Force -Path $tools, $private | Out-Null

if (!$ServerIP) {
    $connection = Get-NetIPConfiguration | Where-Object {
        $_.IPv4DefaultGateway -and $_.NetAdapter.HardwareInterface -and $_.NetAdapter.Status -eq 'Up'
    } | Select-Object -First 1
    if (!$connection) { throw 'No LAN adapter found. Run setup.ps1 -ServerIP YOUR_IP' }
    $ServerIP = $connection.IPv4Address.IPAddress
}
[void][System.Net.IPAddress]::Parse($ServerIP)

function Download($url, $destination) {
    if (!(Test-Path -LiteralPath $destination)) {
        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $destination
    }
}

function Run($program, $arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "Command failed: $program" }
}

$broker = Join-Path $tools 'mosquitto\mosquitto.exe'
if (!(Test-Path -LiteralPath $broker)) {
    Download 'https://github.com/ip7z/7zip/releases/download/26.06/7zr.exe' (Join-Path $tools '7zr.exe')
    Download 'https://github.com/ip7z/7zip/releases/download/26.06/7z2606-x64.exe' (Join-Path $tools '7zip-installer.exe')
    Download 'https://mosquitto.org/files/binary/win64/mosquitto-2.1.4-install-windows-x64.exe' (Join-Path $tools 'mosquitto-installer.exe')
    Run (Join-Path $tools '7zr.exe') @('x', (Join-Path $tools '7zip-installer.exe'), "-o$tools\7zip", '-y') | Out-Null
    Run (Join-Path $tools '7zip\7z.exe') @('x', (Join-Path $tools 'mosquitto-installer.exe'), "-o$tools\mosquitto", '-y') | Out-Null
}

$python = Join-Path $tools 'venv\Scripts\python.exe'
if (!(Test-Path -LiteralPath $python)) { Run 'python' @('-m', 'venv', (Join-Path $tools 'venv')) }
Run $python @('-m', 'pip', 'install', 'paho-mqtt==2.1.0', '--disable-pip-version-check')

$openssl = (Get-Command openssl -ErrorAction SilentlyContinue).Source
if (!$openssl) { $openssl = 'C:\Program Files\Git\usr\bin\openssl.exe' }
if (!(Test-Path -LiteralPath $openssl)) { throw 'OpenSSL is required (it is included with Git for Windows).' }

Push-Location -LiteralPath $private
try {
    if (!(Test-Path -LiteralPath 'ca.crt')) {
        Run $openssl @('req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '3650',
            '-keyout', 'ca.key', '-out', 'ca.crt', '-subj', '/CN=Greenhouse Local CA',
            '-addext', 'basicConstraints=critical,CA:TRUE', '-addext', 'keyUsage=critical,keyCertSign,cRLSign')
    }
    $settings = $null
    if (Test-Path -LiteralPath 'settings.json') { $settings = Get-Content -LiteralPath 'settings.json' -Raw | ConvertFrom-Json }
    if (!$settings -or $settings.host -ne $ServerIP -or !(Test-Path -LiteralPath 'server.crt')) {
        Run $openssl @('req', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'server.key',
            '-out', 'server.csr', '-subj', "/CN=$ServerIP")
        "subjectAltName=IP:$ServerIP,IP:127.0.0.1`nextendedKeyUsage=serverAuth`nkeyUsage=digitalSignature,keyEncipherment" |
            Set-Content -LiteralPath 'server.ext' -Encoding ASCII
        Run $openssl @('x509', '-req', '-in', 'server.csr', '-CA', 'ca.crt', '-CAkey', 'ca.key',
            '-CAcreateserial', '-out', 'server.crt', '-days', '365', '-extfile', 'server.ext')
    }
    if (!$settings) {
        $settings = [pscustomobject]@{
            host = $ServerIP; port = 8883; username = 'greenhouse_server'
            password = [guid]::NewGuid().ToString('N'); device_password = [guid]::NewGuid().ToString('N')
        }
    }
    $settings.host = $ServerIP
    $settings | ConvertTo-Json | Set-Content -LiteralPath 'settings.json' -Encoding ASCII
    $passwd = Join-Path $tools 'mosquitto\mosquitto_passwd.exe'
    Run $passwd @('-b', '-c', 'passwords', 'greenhouse_01', $settings.device_password)
    Run $passwd @('-b', 'passwords', 'greenhouse_server', $settings.password)
} finally { Pop-Location }

@"
listener 8883 $ServerIP
allow_anonymous false
password_file private/passwords
acl_file private/acl
cafile private/ca.crt
certfile private/server.crt
keyfile private/server.key
log_type all
"@ | Set-Content -LiteralPath (Join-Path $private 'mosquitto.conf') -Encoding ASCII
@'
user greenhouse_01
topic write greenhouse/greenhouse_01/telemetry
topic write greenhouse/greenhouse_01/status
topic read greenhouse/greenhouse_01/ack

user greenhouse_server
topic read greenhouse/greenhouse_01/telemetry
topic read greenhouse/greenhouse_01/status
topic write greenhouse/greenhouse_01/ack
'@ | Set-Content -LiteralPath (Join-Path $private 'acl') -Encoding ASCII

$configPath = Join-Path $private 'device-config.h'
$ca = (Get-Content -LiteralPath (Join-Path $private 'ca.crt') -Raw).Trim()
$config = Get-Content -LiteralPath (Join-Path $projectRoot 'config.example.h') -Raw
$config = $config.Replace('#include "ca_certificate.h"', '')
$config = $config.Replace('mqtt.greenhouse.wgsystem.org', $ServerIP).Replace('pool.ntp.org', $ServerIP)
$config = $config.Replace('MQTT_PASSWORD[] = ""', "MQTT_PASSWORD[] = `"$($settings.device_password)`"")
$config += "`nconstexpr char MQTT_CA[] = R`"PEM(`n$ca`n)PEM`";`n"
[System.IO.File]::WriteAllText($configPath, $config, [System.Text.UTF8Encoding]::new($false))
Write-Host "Local MQTT ready: $ServerIP`:8883. ESP32 example: server\private\device-config.h"
