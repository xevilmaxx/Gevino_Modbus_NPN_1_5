<#
.SYNOPSIS
  Discovers Gevino boards by pure UDP broadcast and prints a bordered table.

.DESCRIPTION
  Discovery is UDP ONLY. A GEVINO_DISCOVER_V1 datagram is sent to UDP/65280
  out of EVERY IPv4 adapter (limited broadcast 255.255.255.255 plus that
  adapter's directed broadcast, from a socket bound to the adapter's IP) -
  the board only has to be reachable on one segment. Every board still
  inside its boot-time discovery
  window (first 5 min after boot) answers with the same key=value identity
  payload as GET /api/info: MAC, IP, subnet mask, gateway, DNS, firmware
  build, OTA state and Modbus client count.

  There is deliberately no TCP fallback: if a board answers TCP you already
  know its IP manually, so scanning port 80 would prove nothing. (HTTP is
  still used afterwards, only to change network settings on boards that UDP
  discovery just found - see -NewIp etc.)

  After the table is printed, an interactive prompt lets you pick board(s)
  by number and edit IP / subnet mask / gateway / DNS / MAC per board.
  Each field shows its current value; pressing Enter keeps the original.
  A summary is shown before anything is staged, with a final choice of
  stage-only or commit (reboot). This prompt is skipped with -Json, with
  command-line -New* parameters, and in non-interactive shells.

  Requirements for a reply to arrive:
  - board and PC on the same L2 broadcast domain (broadcasts do not cross
    routers, and Wi-Fi client isolation can block them);
  - the board must consider the PC's IP on-link (subnet masks must overlap),
    otherwise its unicast UDP reply is sent via its gateway and times out;
  - the PC firewall must allow the inbound UDP reply to powershell.exe.

.PARAMETER TargetIp
  Send the probe as a UDP unicast to this one IP instead of broadcasting.
  Diagnostic only: still pure UDP, still subject to the 5-min boot window.

.PARAMETER Broadcast
  Directed broadcast address to probe in addition to 255.255.255.255,
  e.g. 192.168.40.255. By default each adapter's own directed broadcast is
  derived from its IP/prefix and probed from that adapter.

.PARAMETER UdpPort
  UDP discovery port. Default 65280.

.PARAMETER ListenMs
  How long to listen for UDP replies. Default 3000.

.PARAMETER Json
  Emit JSON instead of the bordered table.

.PARAMETER Password
  Web UI password for -NewIp/-NewMask/... operations. Default pwd.

.PARAMETER NewIp / NewMask / NewGateway / NewDns / NewMac
  Non-interactive mode: stage these network settings on every discovered
  board (two-phase commit). Fields not given keep the board's current
  values. If none are given (and no -Apply), the interactive alter prompt
  is shown after discovery instead.

.PARAMETER Apply
  Commit staged network settings (with -New* mode, or at the prompt in
  interactive mode). Without it, settings are only staged.

.EXAMPLE
  .\Find-Gevino.ps1
  UDP broadcast discovery; prints a bordered table, then interactively
  offers to alter chosen boards (Enter keeps each field's current value).

.EXAMPLE
  .\Find-Gevino.ps1 -Broadcast 192.168.40.255 -ListenMs 5000 -Json

.EXAMPLE
  .\Find-Gevino.ps1 -TargetIp 192.168.40.79
  UDP unicast probe to one known board (diagnostic).

.EXAMPLE
  .\Find-Gevino.ps1 -NewIp 192.168.50.10 -NewMask 255.255.255.0 -NewGateway 192.168.50.1 -Apply
#>
param(
    [string]$TargetIp,
    [switch]$Json,
    [string]$Broadcast,
    [int]$UdpPort = 65280,
    [int]$ListenMs = 3000,
    [string]$Password = 'pwd',
    [string]$NewIp,
    [string]$NewMask,
    [string]$NewGateway,
    [string]$NewDns,
    [string]$NewMac,
    [switch]$Apply
)

$ErrorActionPreference = 'Stop'

function NumToIp([long]$n) {
    return (([int](($n -shr 24) -band 255)).ToString() + '.' +
            ([int](($n -shr 16) -band 255)).ToString() + '.' +
            ([int](($n -shr 8)  -band 255)).ToString() + '.' +
            ([int]($n           -band 255)).ToString())
}

function IpToNum([string]$ip) {
    $b = [byte[]]$ip.Split('.')
    return ([long]$b[0] * 16777216) + ([long]$b[1] * 65536) + ([long]$b[2] * 256) + [long]$b[3]
}

function PrefixToMaskNum([int]$prefix) {
    if ($prefix -ge 32) { return [long]4294967295L }
    return (([long]4294967295L) -shl (32 - $prefix)) -band [long]4294967295L
}

function BroadcastFor([string]$ip, [int]$prefix) {
    $mask = PrefixToMaskNum $prefix
    $net  = (IpToNum $ip) -band $mask
    $bc   = $net -bor ((-bnot $mask) -band [long]4294967295L)
    return NumToIp $bc
}

# Enumerate EVERY IPv4 address/adapter that could carry a broadcast: the board
# may sit on any segment (wired, Wi-Fi, USB-C dock, host-only...), so discovery
# probes all of them and whichever segment answers wins. Loopback and the
# unspecified address are the only exclusions; APIPA adapters are included
# because a limited broadcast from them still reaches their physical link.
# Sorted gateway-owning NICs first, then by interface metric, for display.
function Get-AllIpv4Interfaces {
    $gwIf = @{}
    foreach ($r in (Get-NetRoute -DestinationPrefix '0.0.0.0/0' -ErrorAction SilentlyContinue)) {
        $gwIf[[int]$r.InterfaceIndex] = $true
    }
    $candidates = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
        Where-Object {
            $_.IPAddress -notlike '127.*' -and
            $_.IPAddress -ne '0.0.0.0'
        } |
        Sort-Object -Unique -Property IPAddress
    if (-not $candidates) { return @() }
    return @($candidates | Sort-Object -Property @(
        @{ Expression = { if ($gwIf.ContainsKey([int]$_.InterfaceIndex)) { 0 } else { 1 } } },
        @{ Expression = {
            $a = Get-NetAdapter -InterfaceIndex $_.InterfaceIndex -ErrorAction SilentlyContinue
            if ($a) { [int]$a.InterfaceMetric } else { 999 }
        } }
    ))
}

# Raw UDP socket with SO_REUSEADDR + SO_BROADCAST, bound to $bindIp:$port.
# ReuseAddress lets several NIC-bound sockets share the receiver's port:
# unicast replies land on the NIC-specific socket, broadcast replies on the
# any-address receiver. ExclusiveAddressUse must be cleared before Bind.
function New-DiscoverySocket([string]$bindIp, [int]$port) {
    $s = [System.Net.Sockets.Socket]::new(
        [System.Net.Sockets.AddressFamily]::InterNetwork,
        [System.Net.Sockets.SocketType]::Dgram,
        [System.Net.Sockets.ProtocolType]::Udp)
    $s.ExclusiveAddressUse = $false
    $s.SetSocketOption([System.Net.Sockets.SocketOptionLevel]::Socket,
                       [System.Net.Sockets.SocketOptionName]::ReuseAddress, $true)
    $s.SetSocketOption([System.Net.Sockets.SocketOptionLevel]::Socket,
                       [System.Net.Sockets.SocketOptionName]::Broadcast, $true)
    $s.Bind([System.Net.IPEndPoint]::new([System.Net.IPAddress]::Parse($bindIp), $port))
    return $s
}

function Convert-InfoText([string]$text) {
    $info = @{}
    foreach ($line in ($text -split "`r?`n")) {
        if ($line -match '^[A-Za-z][A-Za-z0-9_]*=') {
            $idx = $line.IndexOf('=')
            $info[$line.Substring(0, $idx)] = $line.Substring($idx + 1)
        }
    }
    return $info
}

function Test-Ipv4([string]$value) {
    $parts = $value.Split('.')
    if ($parts.Count -ne 4) { return $false }
    foreach ($p in $parts) {
        if ($p -notmatch '^\d{1,3}$') { return $false }
        if ([int]$p -gt 255) { return $false }
    }
    return $true
}

function Test-MacAddress([string]$value) {
    return [bool]($value -match '^([0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}$')
}

# Prompt for one field showing its current value; empty input keeps the
# original. Invalid input is re-prompted (Enter always keeps the original).
function Read-FieldWithDefault([string]$label, [string]$current, [scriptblock]$validator) {
    while ($true) {
        $answer = Read-Host "$label [$current] (Enter = keep)"
        if ([string]::IsNullOrWhiteSpace($answer)) { return $current }
        $answer = $answer.Trim()
        if (& $validator $answer) { return $answer }
        Write-Warning "Invalid $label '$answer' - enter a valid value, or press Enter to keep $current."
    }
}

# $values must contain the FULL set (Ip/Mask/Gateway/Dns/Mac): the firmware
# stage endpoint requires all five, so unchanged fields are sent back with
# their current values. $doApply=$false stages only; $true also commits.
function Set-GevinoNetwork([object]$board, [hashtable]$values, [bool]$doApply) {
    $base = "http://$($board.Ip)"
    $session = $null
    Invoke-WebRequest -Uri "$base/login" -Method Post `
        -ContentType 'application/x-www-form-urlencoded' `
        -Body "pwd=$([uri]::EscapeDataString($Password))" `
        -SessionVariable session -UseBasicParsing -TimeoutSec 10 | Out-Null

    $parts = @(
        'stage=1',
        "ip=$([uri]::EscapeDataString($values['Ip']))",
        "mask=$([uri]::EscapeDataString($values['Mask']))",
        "gw=$([uri]::EscapeDataString($values['Gateway']))",
        "dns=$([uri]::EscapeDataString($values['Dns']))",
        "mac=$([uri]::EscapeDataString($values['Mac']))"
    )

    $uri = "$base/api/network?" + ($parts -join '&')
    $staged = Invoke-WebRequest -Uri $uri -Method Post -WebSession $session `
        -UseBasicParsing -TimeoutSec 10
    Write-Host "  $($board.Ip) staged: $($staged.Content.Trim())" -ForegroundColor Yellow

    if ($doApply) {
        $committed = Invoke-WebRequest -Uri "$base/api/network?commit=1" -Method Post `
            -WebSession $session -UseBasicParsing -TimeoutSec 10
        Write-Host "  $($board.Ip) committed: $($committed.Content.Trim())" -ForegroundColor Green
        Write-Warning "$($board.Ip) is rebooting; it may move to the new address."
    } else {
        Write-Host "  $($board.Ip) staged only (not committed)." -ForegroundColor Cyan
    }
}

# Interactive alter flow: choose board(s) by number, then edit each field
# (Enter = keep original). Nothing is staged until the summary is confirmed.
function Invoke-InteractiveAlter([array]$boards) {
    Write-Host ''
    Write-Host '--- Alter a discovered board ---' -ForegroundColor Cyan
    for ($i = 0; $i -lt $boards.Count; $i++) {
        Write-Host ("  {0}) {1}  MAC {2}" -f ($i + 1), $boards[$i].Ip, $boards[$i].Mac)
    }

    $selectionText = Read-Host 'Enter board number(s) to alter (e.g. 1, or 1,3, or all); press Enter to finish without changes'
    if ([string]::IsNullOrWhiteSpace($selectionText)) {
        Write-Host 'No changes made.'
        return
    }
    $selectionText = $selectionText.Trim()

    $selected = @()
    if ($selectionText -match '^all$') {
        $selected = @(0..($boards.Count - 1))
    } else {
        foreach ($token in ($selectionText -split '[,\s]+' | Where-Object { $_ })) {
            $num = 0
            if ([int]::TryParse($token, [ref]$num) -and $num -ge 1 -and $num -le $boards.Count) {
                if (($num - 1) -notin $selected) { $selected += ($num - 1) }
            } else {
                Write-Warning "Ignoring invalid selection '$token' (enter 1-$($boards.Count), 'all', or Enter)."
            }
        }
    }
    # NOTE: @() += 0 unwraps to scalar 0 in PowerShell, so test by element
    # count - '-not $selected' would wrongly reject a selection of board #1.
    if (@($selected).Count -eq 0) {
        Write-Host 'No valid boards selected; no changes made.'
        return
    }

    $ipValid  = { param($v) Test-Ipv4 $v }
    $macValid = { param($v) Test-MacAddress $v }
    $fields = @(
        @{ Key = 'Ip';      Label = 'IP address';  Current = { param($b) $b.Ip };      Valid = $ipValid },
        @{ Key = 'Mask';    Label = 'Subnet mask'; Current = { param($b) $b.Mask };    Valid = $ipValid },
        @{ Key = 'Gateway'; Label = 'Gateway';     Current = { param($b) $b.Gateway }; Valid = $ipValid },
        @{ Key = 'Dns';     Label = 'DNS server';  Current = { param($b) $b.Dns };     Valid = $ipValid },
        @{ Key = 'Mac';     Label = 'MAC address'; Current = { param($b) $b.Mac };     Valid = $macValid }
    )

    $planned = @()
    foreach ($idx in $selected) {
        $board = $boards[$idx]
        Write-Host ''
        Write-Host "Board $($idx + 1): $($board.Ip) (MAC $($board.Mac)) - press Enter on a field to keep its current value." -ForegroundColor Cyan
        $values = @{}
        foreach ($field in $fields) {
            $current = & $field.Current $board
            $values[$field.Key] = Read-FieldWithDefault $field.Label $current $field.Valid
        }
        $changed = @($fields | Where-Object { $values[$_.Key] -ne (& $_.Current $board) } |
                     ForEach-Object { $_.Label })
        $planned += [pscustomobject]@{ Board = $board; Values = $values; Changed = $changed }
    }

    Write-Host ''
    Write-Host '--- Summary ---' -ForegroundColor Cyan
    $anyChange = $false
    foreach ($plan in $planned) {
        if (-not $plan.Changed) {
            Write-Host "  $($plan.Board.Ip): no changes (all fields kept)" -ForegroundColor DarkGray
            continue
        }
        $anyChange = $true
        Write-Host "  $($plan.Board.Ip):"
        foreach ($field in $fields) {
            $old = & $field.Current $plan.Board
            $new = $plan.Values[$field.Key]
            if ($new -ne $old) {
                Write-Host "    $($field.Label): $old -> $new" -ForegroundColor Yellow
            } else {
                Write-Host "    $($field.Label): $old (unchanged)" -ForegroundColor DarkGray
            }
        }
    }
    if (-not $anyChange) {
        Write-Host 'Nothing to alter; no changes made.'
        return
    }

    $commitAnswer = Read-Host "Commit and reboot now? Enter 'y' to commit, anything else = stage only [N]"
    $doApply = $commitAnswer.Trim() -match '^(y|yes)$'

    foreach ($plan in $planned) {
        if (-not $plan.Changed) { continue }
        try {
            Set-GevinoNetwork $plan.Board $plan.Values $doApply
        } catch {
            Write-Warning "Failed to alter $($plan.Board.Ip): $($_.Exception.Message)"
        }
    }
}

function New-FoundObject([hashtable]$info, [string]$answeredAt) {
    return [pscustomobject]@{
        Ip         = $info['ip']
        Mac        = $info['mac']
        Mask       = $info['mask']
        Gateway    = $info['gw']
        Dns        = $info['dns']
        Build      = $info['build']
        Ota        = if ($info['ota'] -eq '1') { 'enabled' } else { 'disabled' }
        Clients    = $info['clients']
        AnsweredAt = $answeredAt
    }
}

# Draw a bordered ASCII table (works in conhost and Windows Terminal alike).
function Show-BorderedTable([array]$rows, [object[]]$columns) {
    if (-not $rows -or $rows.Count -eq 0) { return }
    $widths = @()
    foreach ($c in $columns) {
        $w = [string]$c.Header
        foreach ($r in $rows) {
            $v = $r.($c.Name)
            if ($null -ne $v -and ([string]$v).Length -gt $w.Length) { $w = [string]$v }
        }
        $widths += $w.Length
    }
    $sep = '+' + (($widths | ForEach-Object { '-' * ($_ + 2) }) -join '+') + '+'

    Write-Host $sep
    $line = '|'
    for ($i = 0; $i -lt $columns.Count; $i++) {
        $line += ' ' + ([string]$columns[$i].Header).PadRight($widths[$i]) + ' |'
    }
    Write-Host $line -ForegroundColor Cyan
    Write-Host $sep
    foreach ($r in $rows) {
        $line = '|'
        for ($i = 0; $i -lt $columns.Count; $i++) {
            $v = $r.($columns[$i].Name)
            if ($null -eq $v) { $v = '' }
            $line += ' ' + ([string]$v).PadRight($widths[$i]) + ' |'
        }
        Write-Host $line
    }
    Write-Host $sep
}

function Show-Results([array]$found) {
    $found = @($found | Sort-Object Ip -Unique)

    # Non-interactive mode: -NewIp/-NewMask/... (or -Apply) given on the command
    # line. Fields not overridden keep the board's current values (the firmware
    # stage endpoint needs the full set, so originals are sent back unchanged).
    $hasAutoChanges = [bool]($NewIp -or $NewMask -or $NewGateway -or $NewDns -or $NewMac -or $Apply)
    if ($hasAutoChanges) {
        foreach ($board in $found) {
            $values = @{
                Ip      = if ($NewIp)      { $NewIp }      else { $board.Ip }
                Mask    = if ($NewMask)    { $NewMask }    else { $board.Mask }
                Gateway = if ($NewGateway) { $NewGateway } else { $board.Gateway }
                Dns     = if ($NewDns)     { $NewDns }     else { $board.Dns }
                Mac     = if ($NewMac)     { $NewMac }     else { $board.Mac }
            }
            try {
                Set-GevinoNetwork $board $values ([bool]$Apply)
            } catch {
                Write-Warning "Failed to alter $($board.Ip): $($_.Exception.Message)"
            }
        }
    }

    if ($Json) {
        $found | ConvertTo-Json -Depth 3
        return
    }

    if ($found.Count -eq 0) {
        Write-Host 'No Gevino boards answered the UDP probe.' -ForegroundColor Yellow
        Write-Host 'Pure UDP discovery requires: same broadcast domain (no router / Wi-Fi isolation between PC and board), overlapping subnet masks, board within 5 min of boot, and the PC firewall allowing inbound UDP replies to powershell.exe.' -ForegroundColor DarkYellow
        return
    }

    Show-BorderedTable $found @(
        @{ Name = 'Ip';      Header = 'IP' },
        @{ Name = 'Mac';     Header = 'MAC' },
        @{ Name = 'Mask';    Header = 'Subnet mask' },
        @{ Name = 'Gateway'; Header = 'Gateway' },
        @{ Name = 'Build';   Header = 'Firmware build' },
        @{ Name = 'Ota';     Header = 'OTA' },
        @{ Name = 'Clients'; Header = 'Clients' }
    )
    Write-Host "Found $($found.Count) Gevino board(s) via UDP." -ForegroundColor Green

    # Interactive alter flow (skipped for -Json, command-line -New* mode, and
    # non-interactive shells where Read-Host has no console to prompt on).
    # GEVINO_FORCE_INTERACTIVE=1 overrides the redirect check (piped answers).
    if (-not $hasAutoChanges -and (-not [Console]::IsInputRedirected -or $env:GEVINO_FORCE_INTERACTIVE -eq '1')) {
        Invoke-InteractiveAlter $found
    }
}

# --- Pure UDP discovery -----------------------------------------------------
# Broadcast mode probes EVERY adapter: one sender socket bound to each NIC IP
# (same source port, SO_REUSEADDR), each sending limited broadcast plus that
# NIC's directed broadcast. The board only has to be reachable on ONE segment.
# A shared any-address receiver on the same port catches broadcast replies
# (Windows does not reliably deliver those to a NIC-bound socket); unicast
# replies land on the NIC-specific socket that sent the probe.
$interfaces = @(Get-AllIpv4Interfaces)
if (-not $interfaces) { throw 'No IPv4 interfaces found. Pass -Broadcast explicitly.' }

$receiver = New-DiscoverySocket '0.0.0.0' 0
$replyPort = ([System.Net.IPEndPoint]$receiver.LocalEndPoint).Port
$sockets = @($receiver)
$probeLog = @()
$msg = [System.Text.Encoding]::ASCII.GetBytes('GEVINO_DISCOVER_V1')

try {
    if ($TargetIp) {
        # Diagnostic unicast: one probe, normal routing picks the source NIC.
        $dest = [System.Net.IPAddress]::Parse($TargetIp)
        $ep = [System.Net.IPEndPoint]::new($dest, $UdpPort)
        $receiver.SendTo($msg, $msg.Length, [System.Net.Sockets.SocketFlags]::None, $ep) | Out-Null
        $probeLog += "unicast -> $TargetIp"
    } else {
        foreach ($iface in $interfaces) {
            try {
                $sock = New-DiscoverySocket $iface.IPAddress $replyPort
            } catch {
                $probeLog += "$($iface.IPAddress)/$($iface.PrefixLength) ($($iface.InterfaceAlias)): bind failed ($($_.Exception.Message))"
                continue
            }
            $sockets += $sock

            if ($Broadcast) {
                $directed = [System.Net.IPAddress]::Parse($Broadcast)
            } else {
                $directed = [System.Net.IPAddress]::Parse((BroadcastFor $iface.IPAddress ([int]$iface.PrefixLength)))
            }
            $targets = @([System.Net.IPAddress]::Broadcast)
            if ($directed.ToString() -ne [System.Net.IPAddress]::Broadcast.ToString()) {
                $targets += $directed
            }
            $sentTo = @()
            foreach ($target in $targets) {
                try {
                    $ep = [System.Net.IPEndPoint]::new($target, $UdpPort)
                    $sock.SendTo($msg, $msg.Length, [System.Net.Sockets.SocketFlags]::None, $ep) | Out-Null
                    $sentTo += $target.ToString()
                } catch {
                    # interface down / no route - another adapter may still answer
                }
            }
            $probeLog += "$($iface.IPAddress)/$($iface.PrefixLength) ($($iface.InterfaceAlias)) -> $($sentTo -join ', ')"
        }
    }

    Write-Host "Probing $($interfaces.Count) adapter(s) with GEVINO_DISCOVER_V1 on UDP/$UdpPort (reply port $replyPort), listening ${ListenMs} ms ..." -ForegroundColor Cyan
    foreach ($line in $probeLog) { Write-Host "  $line" -ForegroundColor DarkGray }

    $found = @()
    $deadline = (Get-Date).AddMilliseconds($ListenMs)
    while ((Get-Date) -lt $deadline) {
        foreach ($sock in $sockets) {
            while ($sock.Poll(0, [System.Net.Sockets.SelectMode]::SelectRead)) {
                $remoteEp = [System.Net.EndPoint][System.Net.IPEndPoint]::new([System.Net.IPAddress]::Any, 0)
                $buf = New-Object byte[] 1024
                try {
                    $n = $sock.ReceiveFrom($buf, [ref]$remoteEp)
                } catch { break }
                if ($n -le 0) { continue }
                $info = Convert-InfoText ([System.Text.Encoding]::UTF8.GetString($buf, 0, $n))
                if ($info.ContainsKey('mac') -and $info.ContainsKey('ip')) {
                    $found += New-FoundObject $info $remoteEp.Address.ToString()
                }
            }
        }
        Start-Sleep -Milliseconds 50
    }
} finally {
    foreach ($sock in $sockets) { try { $sock.Close() } catch { } }
}

Show-Results $found
