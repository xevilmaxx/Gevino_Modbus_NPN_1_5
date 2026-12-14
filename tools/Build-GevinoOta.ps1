<#
.SYNOPSIS
  Recompiles the sketch, packs the fresh .bin into a Gevino OTA container and
  optionally pushes it to the board over Ethernet.

.DESCRIPTION
  By default the script runs arduino-cli with --clean first, so a full rebuild
  happens even when no source changed. That guarantees the .bin is fresh and
  that the firmware's __DATE__/__TIME__ build stamp advances - useful to prove
  an OTA update really took effect.

  It then prepends the 256-byte "GEV1" header (magic, length, CRC32, version)
  so the /update endpoint and the .sketch_boot bootloader can validate the image.

  Output: <binary-name>.ota in the sketch folder (header + raw .bin, ready to POST)

  -Flash is an optional second delivery path: it writes the raw .bin straight
  to a board COM port with bossac over USB (no OTA container, no Ethernet).
  Off by default - running with no arguments only compiles and packages.

.PARAMETER Binary
  Explicit .bin to package. Implies compile is skipped.

.PARAMETER Output
  Destination .ota path. Default: <binary-name>.ota in the sketch folder.

.PARAMETER Version
  uint32 build/version token written into the GEV1 header (cosmetic; bootloader ignores it).

.PARAMETER Upload
  After packaging, log in and POST the .ota container to /update over Ethernet.

.PARAMETER BoardIp
  Board IP used by -Upload and the printed upload URL. Default 192.168.40.79.

.PARAMETER Password
  Web UI password used by -Upload. Default pwd.

.PARAMETER Flash
  Flash the raw .bin directly to a USB COM port with bossac. Off by default.

.PARAMETER Port
  COM port for -Flash (e.g. COM4). Auto-detected from Arduino Zero devices when omitted.

.PARAMETER Bossac
  Path to bossac.exe. Defaults to the Arduino SAMD core's bundled tool.

.PARAMETER Cli
  Path to arduino-cli.exe. Defaults to the Arduino IDE bundled CLI.

.PARAMETER Fqbn
  Board FQBN used by the fresh compile. Default arduino:samd:arduino_zero_native.

.PARAMETER BuildPath
  Build folder used by the fresh compile. Default under %LOCALAPPDATA%\arduino\sketches.

.PARAMETER NoRebuild
  Skip the default --clean recompile and use an existing/auto-detected .bin.

.PARAMETER Help
  Show this help and exit.

.EXAMPLE
  # Full rebuild + package (default; no upload)
  .\Build-GevinoOta.ps1

.EXAMPLE
  # Full rebuild + package + push over Ethernet
  .\Build-GevinoOta.ps1 -Upload -BoardIp 192.168.40.79 -Password pwd

.EXAMPLE
  # Full rebuild + package + flash raw .bin directly over USB
  .\Build-GevinoOta.ps1 -Flash -Port COM4

.EXAMPLE
  # Show help
  .\Build-GevinoOta.ps1 -Help

.EXAMPLE
  # Skip compilation, package an existing binary
  .\Build-GevinoOta.ps1 -NoRebuild -Binary .\GevinoModbus_NPN_1.5.ino.bin
#>
param(
    [string]$Binary,
    [string]$Output,
    [uint32]$Version = 0,
    [switch]$Upload,
    [string]$BoardIp = '192.168.40.79',
    [string]$Password = 'pwd',
    [string]$Cli = 'C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe',
    [string]$Fqbn = 'arduino:samd:arduino_zero_native',
    [string]$BuildPath = "$env:LOCALAPPDATA\arduino\sketches\GevinoOtaBuild",
    [switch]$NoRebuild,
    [switch]$Flash,
    [string]$Port,
    [string]$Bossac = "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\bossac\1.7.0-arduino3\bossac.exe",
    [switch]$Help
)

$ErrorActionPreference = 'Stop'

if ($Help) {
    Get-Help $MyInvocation.MyCommand.Path -Detailed
    exit 0
}

$HeaderSize = 256
$MaxPayload = 0x1E000          # 120 KiB, must match GEVINO_APP_IMAGE_MAX
$Magic = 0x31475647            # "GEV1"

# --- Fresh compile (default) ----------------------------------------------
$sketchDir = Split-Path -Parent $PSScriptRoot
$candidates = @()

if ($Binary) {
    Write-Host 'Explicit -Binary given; compilation skipped.' -ForegroundColor Yellow
} elseif ($NoRebuild) {
    Write-Host 'Compilation skipped (-NoRebuild); using existing binary.' -ForegroundColor Yellow
} else {
    if (-not (Test-Path $Cli)) {
        throw "arduino-cli not found: $Cli`nPass -Cli <path> to the Arduino IDE bundled CLI."
    }
    Write-Host "Recompiling ($Fqbn) with --clean ..." -ForegroundColor Cyan
    $compileArgs = @(
        'compile', '--fqbn', $Fqbn,
        '--libraries', "$env:LOCALAPPDATA\Arduino15\libraries",
        '--build-path', $BuildPath,
        '--clean', $sketchDir
    )
    & $Cli @compileArgs
    if ($LASTEXITCODE -ne 0) { throw "Arduino compile failed with $LASTEXITCODE" }

    $freshBin = Join-Path $BuildPath 'GevinoModbus_NPN_1.5.ino.bin'
    if (-not (Test-Path $freshBin)) { throw "Compile succeeded but $freshBin is missing" }
    $Binary = $freshBin
    Write-Host "Fresh binary: $Binary" -ForegroundColor Green
}

# --- Locate the compiled binary -------------------------------------------
# Arduino IDE writes "Export compiled Binary" into the sketch folder, but a
# normal Verify/Upload only leaves the .bin in the per-sketch build cache.
if ($Binary) {
    if (-not (Test-Path $Binary)) {
        Write-Host "Binary not found: $Binary" -ForegroundColor Red
        Write-Host 'Available candidates:' -ForegroundColor Yellow
        Get-ChildItem $sketchDir -Filter '*.bin' -File -ErrorAction SilentlyContinue |
            ForEach-Object { Write-Host "  $($_.FullName)" }
        Get-ChildItem "$env:LOCALAPPDATA\arduino\sketches" -Recurse -Filter '*.ino.bin' -File -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime -Descending | Select-Object -First 5 |
            ForEach-Object { Write-Host "  $($_.FullName)" }
        throw 'Export the binary first: Arduino IDE -> Sketch -> Export compiled Binary'
    }
    $Binary = (Resolve-Path $Binary).Path
} else {
    $candidates += Get-ChildItem $BuildPath -Filter 'GevinoModbus_NPN_1.5.ino.bin' -File -ErrorAction SilentlyContinue
    $candidates += Get-ChildItem $sketchDir -Filter '*.ino.bin' -File -ErrorAction SilentlyContinue
    $candidates += Get-ChildItem $sketchDir -Filter '*.bin' -File -ErrorAction SilentlyContinue |
                   Where-Object { $_.Extension -eq '.bin' -and $_.Name -notlike '*.ota' }
    $candidates += Get-ChildItem "$env:LOCALAPPDATA\arduino\sketches" -Recurse `
                   -Filter 'GevinoModbus_NPN_1.5.ino.bin' -File -ErrorAction SilentlyContinue
    $candidates += Get-ChildItem "$env:LOCALAPPDATA\arduino\sketches" -Recurse `
                   -Filter '*.ino.bin' -File -ErrorAction SilentlyContinue

    $found = $candidates | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $found) {
        throw 'No compiled .bin found. In Arduino IDE: Sketch -> Export compiled Binary (or just Verify once).'
    }
    $Binary = $found.FullName
    Write-Host "Auto-detected binary: $Binary" -ForegroundColor Green
}

$payload = [System.IO.File]::ReadAllBytes($Binary)
if ($payload.Length -eq 0) { throw 'Binary is empty' }
if ($payload.Length -gt $MaxPayload) {
    throw "Binary is $($payload.Length) bytes; maximum is $MaxPayload (0x$('{0:X}' -f $MaxPayload))"
}
if ($payload.Length -lt 8) { throw 'Binary is too small to be a valid sketch' }

# --- CRC32 (reflected, poly 0xEDB88320, init/xor 0xFFFFFFFF) ---------------
# Use Int64 internally: PowerShell's -bxor on UInt32 can yield a negative
# Int32, which cannot be cast back to UInt32.
$table = New-Object long[] 256
for ($n = 0; $n -lt 256; $n++) {
    $c = [long]$n
    for ($k = 0; $k -lt 8; $k++) {
        if ($c -band 1) {
            $c = (($c -shr 1) -bxor 0xEDB88320L) -band 0xFFFFFFFFL
        } else {
            $c = ($c -shr 1) -band 0xFFFFFFFFL
        }
    }
    $table[$n] = $c
}
# The L suffix matters: without it PowerShell parses 0xFFFFFFFF as Int32 -1.
$crc = [long]0xFFFFFFFFL
foreach ($b in $payload) {
    $idx = [int](($crc -bxor [long]$b) -band 0xFF)
    $crc = (($crc -shr 8) -bxor [long]$table[$idx]) -band 0xFFFFFFFFL
}
$crc = ($crc -bxor 0xFFFFFFFFL) -band 0xFFFFFFFFL
$crcHex = '{0:X8}' -f $crc

# --- Header -----------------------------------------------------------------
$container = New-Object byte[] ($HeaderSize + $payload.Length)
function Write-U32([byte[]]$buf, [int]$off, [uint32]$v) {
    $buf[$off]     = [byte]($v -band 0xFF)
    $buf[$off + 1] = [byte](($v -shr 8) -band 0xFF)
    $buf[$off + 2] = [byte](($v -shr 16) -band 0xFF)
    $buf[$off + 3] = [byte](($v -shr 24) -band 0xFF)
}
Write-U32 $container 0  $Magic
Write-U32 $container 4  ([uint32]$payload.Length)
Write-U32 $container 8  $crc
Write-U32 $container 12 $Version
# bytes 16..255 stay zero (reserved)
[Array]::Copy($payload, 0, $container, $HeaderSize, $payload.Length)

if (-not $Output) { $Output = Join-Path $sketchDir ((Split-Path -Leaf $Binary) + '.ota') }
[System.IO.File]::WriteAllBytes($Output, $container)

Write-Host ''
Write-Host 'GEVINO OTA package' -ForegroundColor Cyan
Write-Host "  Input     : $Binary"
Write-Host "  Payload   : $($payload.Length) bytes"
Write-Host "  CRC32     : 0x$crcHex"
Write-Host "  Version   : $Version"
Write-Host "  Output    : $Output ($($container.Length) bytes)"
Write-Host "  Upload URL: http://$BoardIp/update?crc=$crcHex"
Write-Host ''

if ($Upload) {
    $base = "http://$BoardIp"
    Write-Host "Logging in to $base ..."
    $session = $null
    $login = Invoke-WebRequest -Uri "$base/login" -Method Post `
        -ContentType 'application/x-www-form-urlencoded' `
        -Body "pwd=$([uri]::EscapeDataString($Password))" `
        -SessionVariable session -UseBasicParsing -TimeoutSec 15
    if ($login.StatusCode -ne 200 -and $login.StatusCode -ne 303) {
        throw "Login returned $($login.StatusCode)"
    }
    $uri = "$base/update?crc=$crcHex"
    Write-Host "Uploading to $uri ..."
    $resp = Invoke-WebRequest -Uri $uri -Method Post `
        -ContentType 'application/octet-stream' -InFile $Output `
        -WebSession $session -UseBasicParsing -TimeoutSec 600
    Write-Host "Board answered ($($resp.StatusCode)): $($resp.Content)"
    Write-Host 'The board will reset and the bootloader will apply the image.'
}

# --- Optional direct USB flash of the raw .bin ------------------------------
# Distinct from -Upload: this writes the plain Arduino binary at flash offset
# 0x2000 via bossac, with no GEV1 container and no Ethernet. Requires the board
# to enumerate as a native-USB COM port (double-tap RESET if it does not).
if ($Flash) {
    if (-not (Test-Path $Bossac)) {
        $foundBossac = Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\bossac" `
            -Recurse -Filter 'bossac.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($foundBossac) { $Bossac = $foundBossac.FullName }
        else { throw "bossac.exe not found; pass -Bossac <path>." }
    }

    if (-not $Port) {
        $dev = Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
               Where-Object { $_.FriendlyName -match 'Arduino Zero' -and $_.FriendlyName -match 'COM(\d+)' } |
               Select-Object -First 1
        if ($dev) { $Port = [regex]::Match($dev.FriendlyName, 'COM(\d+)').Value }
        else {
            throw 'No Arduino Zero COM port found. Double-tap RESET on the board, or pass -Port COMx.'
        }
    }

    Write-Host "Flashing raw binary $Binary to $Port with bossac ..." -ForegroundColor Cyan
    Write-Host '  (writes at 0x2000; BOSSA bootloader is protected by BOOTPROT)'
    & $Bossac -i -d --port $Port -U true -i -e -w -v $Binary -R
    if ($LASTEXITCODE -ne 0) { throw "bossac failed with $LASTEXITCODE" }
    Write-Host 'Done. The board should re-enumerate as Arduino Zero (COMx).'
}
