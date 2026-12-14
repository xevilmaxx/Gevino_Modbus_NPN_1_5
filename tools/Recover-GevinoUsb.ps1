<#
.SYNOPSIS
  Recovers a Gevino / Arduino Zero board whose native USB port shows
  "Unknown USB Device (Device Descriptor Request Failed)" (Code 43).

.DESCRIPTION
  The bad firmware lives at 0x2000. The 8 KB BOSSA bootloader at 0x0000 is
  untouched and supports a 500 ms double-tap RESET window, so this script can
  still flash a known-good sketch over the native USB port.

  Steps:
    1) Double-tap RESET on the board (press twice within ~500 ms).
    2) Run this script; it waits for "Arduino Zero bootloader (COMx)" and
       flashes the safe binary with bossac.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\Recover-GevinoUsb.ps1 `
      -Binary "C:\path\GevinoModbus_NPN_1.5.ino.bin"

.EXAMPLE
  # Use the already-compiled safe binary from the Arduino IDE build cache
  powershell -ExecutionPolicy Bypass -File tools\Recover-GevinoUsb.ps1
#>
param(
    [string]$Binary,
    [string]$Port,
    [int]$WaitSeconds = 60
)

$ErrorActionPreference = 'Stop'

if (-not $Binary) {
    $Binary = "$env:LOCALAPPDATA\arduino\sketches\E42D27DD36EEB096C487ADF1D0915658\GevinoModbus_NPN_1.5.ino.bin"
}
if (-not (Test-Path $Binary)) {
    throw "Safe binary not found: $Binary`nCompile the sketch first (OTA bootloader is disabled now), or pass -Binary <path>."
}

$bossac = "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\bossac\1.7.0-arduino3\bossac.exe"
if (-not (Test-Path $bossac)) {
    $found = Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\bossac" -Recurse -Filter bossac.exe | Select-Object -First 1
    if ($found) { $bossac = $found.FullName } else { throw 'bossac.exe not found' }
}

function Get-BootloaderPort {
    $d = Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
         Where-Object { $_.FriendlyName -match 'Arduino Zero bootloader' -and $_.FriendlyName -match 'COM(\d+)' }
    if ($d) {
        return [regex]::Match($d[0].FriendlyName, 'COM(\d+)').Value
    }
    return $null
}

if (-not $Port) {
    Write-Host 'Double-tap RESET on the board now (two presses within ~500 ms).' -ForegroundColor Yellow
    Write-Host "Waiting up to $WaitSeconds s for the BOSSA bootloader COM port..."
    $deadline = (Get-Date).AddSeconds($WaitSeconds)
    while ((Get-Date) -lt $deadline) {
        $Port = Get-BootloaderPort
        if ($Port) { break }
        Start-Sleep -Milliseconds 500
    }
    if (-not $Port) {
        Write-Host ''
        Write-Host 'Bootloader port never appeared. Try in order:' -ForegroundColor Red
        Write-Host '  1. Unplug/replug USB, then double-tap RESET again (fresh POR clears the double-tap word).'
        Write-Host '  2. Use the other USB connector (Programming Port) and select'
        Write-Host '     Tools > Board > Arduino Zero (Programming Port), then Tools > Burn Bootloader / Upload.'
        Write-Host '  3. Use an SWD debugger (Atmel-ICE / J-Link) with openocd to restore'
        Write-Host '     bootloaders/zero/samd21_sam_ba.bin from the SAMD core.'
        exit 1
    }
}

Write-Host "Found BOSSA bootloader on $Port" -ForegroundColor Green
Write-Host "Flashing $Binary ($((Get-Item $Binary).Length) bytes)"
& $bossac -i -d --port $Port -U true -i -e -w -v $Binary -R
if ($LASTEXITCODE -ne 0) { throw "bossac failed with $LASTEXITCODE" }
Write-Host 'Done. The board should enumerate as Arduino Zero (COMx) again.'
