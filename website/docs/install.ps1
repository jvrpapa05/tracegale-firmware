# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Installs a Tracegale server on Windows 10 or 11, from PowerShell opened as administrator:
#
#   irm https://jvrpapa05.github.io/tracegale-firmware/install.ps1 | iex
#
# It turns on Windows' own Linux (WSL), makes a Linux named "Tracegale" that touches nothing else, and runs install.sh in it.
# A scheduled task named "Tracegale" starts it with Windows. If devices on your network should reach it, it also opens ports
# 8443 and 8883 in Windows' firewall. Stopped halfway? Run the same command again.
# To remove all of it, with its data: & "$env:ProgramFiles\Tracegale\uninstall.ps1"
#
# To answer beforehand, set $env:TRACEGALE_DEVICES to yes or no first. To change the answer later, run the same command again.
# Plain ASCII, and nothing newer than PowerShell 5.1, which every Windows has. No "exit": in iex, that closes the person's window.

function Install-Tracegale {
    $ErrorActionPreference = 'Stop'
    $env:WSL_UTF8 = '1'
    $site = 'https://jvrpapa05.github.io/tracegale-firmware'
    if ($env:TRACEGALE_SITE) { $site = $env:TRACEGALE_SITE }
    $linux = 'Tracegale'
    $folder = Join-Path $env:ProgramFiles 'Tracegale'
    $again = 'Then open PowerShell as administrator and run the same command again.'

    # What a program writes to its error output mustn't stop the script, only a failure of its own.
    function Invoke-Quiet([string]$program, [string[]]$arguments) {
        $ErrorActionPreference = 'Continue'
        $text = & $program @arguments 2>&1 | ForEach-Object { "$_" }
        [pscustomobject]@{ Ok = ($LASTEXITCODE -eq 0); Text = (($text -join "`n") -replace "`0", '').Trim() }
    }
    function Write-Step([string]$text) { Write-Host '  ok  ' -ForegroundColor Green -NoNewline; Write-Host $text }

    Write-Host ''
    Write-Host 'Tracegale installer' -ForegroundColor White
    Write-Host ''

    $me = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'This needs administrator rights. Right-click PowerShell in the Start menu, choose "Run as administrator", and run the same command there.'
    }
    if ($env:PROCESSOR_ARCHITECTURE -ne 'AMD64') { throw "Tracegale runs on x86-64 PCs, and this one is $env:PROCESSOR_ARCHITECTURE." }
    if ([Environment]::OSVersion.Version.Build -lt 19041) { throw 'This needs Windows 11, or Windows 10 version 2004 or newer. Run Windows Update first.' }
    $drive = Get-PSDrive -Name $env:SystemDrive.Substring(0, 1)
    if ($drive.Free -lt 10GB) { throw ("Only {0:N0} GB is free on {1}. Tracegale needs at least 10 GB to start." -f ($drive.Free / 1GB), $env:SystemDrive) }

    # Windows' own Linux.
    $wsl = Get-Command wsl.exe -ErrorAction SilentlyContinue
    if (-not $wsl -or -not (Invoke-Quiet 'wsl.exe' @('--version')).Ok) {
        Write-Host '  ..  Turning on Linux in Windows (WSL). This can take a few minutes.'
        $done = Invoke-Quiet 'wsl.exe' @('--install', '--no-distribution')
        if (-not $done.Ok) { throw "Windows couldn't turn on WSL:`n$($done.Text)" }
        Write-Step 'Linux in Windows is on'
        Write-Host ''
        Write-Host 'Restart your PC now.' -ForegroundColor Yellow -NoNewline
        Write-Host " $again"
        return
    }
    $names = (Invoke-Quiet 'wsl.exe' @('--list', '--quiet')).Text -split "`r?`n" | ForEach-Object { $_.Trim() }
    if ($names -notcontains $linux) {
        foreach ($port in 8443, 8883, 8444) {
            if (Get-NetTCPConnection -State Listen -LocalPort $port -ErrorAction SilentlyContinue) {
                throw "Port $port is already in use on this PC, and Tracegale needs it. Is a Tracegale already running here, such as in another Linux? Stop it with: wsl --shutdown"
            }
        }
        Write-Host '  ..  Making a Linux for Tracegale. This downloads about 400 MB.'
        $null = Invoke-Quiet 'wsl.exe' @('--update')
        $done = Invoke-Quiet 'wsl.exe' @('--install', '--distribution', 'Ubuntu-24.04', '--name', $linux, '--no-launch')
        $names = (Invoke-Quiet 'wsl.exe' @('--list', '--quiet')).Text -split "`r?`n" | ForEach-Object { $_.Trim() }
        if (-not $done.Ok -or $names -notcontains $linux) {
            throw "Windows couldn't make it:`n$($done.Text)`nIf it asks for a restart, restart your PC. $again"
        }
    }
    $done = Invoke-Quiet 'wsl.exe' @('-d', $linux, '-u', 'root', '--', 'sh', '-c', 'systemctl is-system-running --wait; test -d /run/systemd/system')
    if (-not $done.Ok) {
        if ($done.Text -match 'HCS_E|0x8037|irtualization|irtual Machine') {
            throw "Linux can't start, because virtualization is off. Turn it on in your PC's BIOS settings (often called VT-x, AMD-V or SVM). $again"
        }
        throw "Linux didn't start:`n$($done.Text)"
    }
    Write-Step 'Linux for Tracegale is ready'
    Write-Host ''

    # Only this PC, or devices on the network too? Asked each time, with the present answer on Enter, so that it can be changed.
    $config = Join-Path $folder 'devices.txt'
    $devices = -not (Test-Path $config) -or (Get-Content $config -TotalCount 1) -eq 'yes'
    $answer = $env:TRACEGALE_DEVICES
    if (-not $answer) {
        Write-Host 'Open this PC to other devices on your network?'
        Write-Host '  Y' -ForegroundColor White -NoNewline
        Write-Host '  Boards on your network can connect to it. Opens ports 8443 and 8883, for your network only.'
        Write-Host '  N' -ForegroundColor White -NoNewline
        Write-Host '  Only this PC can use it. Nothing is opened.'
        $answer = Read-Host "Y or N [$(if ($devices) { 'Y' } else { 'N' })]"
        Write-Host ''
    }
    if ($answer) { $devices = $answer -notmatch '^[Nn]' }
    $name = 'localhost'
    if ($devices) {
        $route = Get-NetRoute -DestinationPrefix '0.0.0.0/0' -ErrorAction SilentlyContinue | Sort-Object { $_.RouteMetric + $_.InterfaceMetric } | Select-Object -First 1
        $address = $null
        if ($route) { $address = Get-NetIPAddress -AddressFamily IPv4 -InterfaceIndex $route.InterfaceIndex -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty IPAddress }
        if (-not $address) { throw "This PC has no network connection. Connect it, and run the same command again." }
        $name = "$address,localhost"
    }

    # A server closed to the network keeps the address it had, for when it's opened again.
    $named = "--name $name"
    if (-not $devices -and (Test-Path $config)) { $named = '' }

    # The same installer as on any Linux. It has this window, so it can ask for what it needs.
    $command = "curl -fsSL $site/install.sh -o /root/install.sh && bash /root/install.sh $named --web no --no-summary"
    # What it writes to its error output is for the person, not a failure of this script, which PowerShell 5.1 makes of it once that is captured.
    $ErrorActionPreference = 'Continue'
    & wsl.exe -d $linux -u root -- bash -c $command
    $installed = $LASTEXITCODE -eq 0
    $ErrorActionPreference = 'Stop'
    if (-not $installed) { throw 'Tracegale is not installed yet. The reason is above.' }

    # Kept running, and started with Windows. In a folder only administrators can change, since the task runs with their rights.
    $null = New-Item -ItemType Directory -Force -Path $folder
    Set-Content -Path $config -Encoding ASCII -Value $(if ($devices) { 'yes' } else { 'no' })
    Set-Content -Path (Join-Path $folder 'start.ps1') -Encoding ASCII -Value @'
# Keeps Tracegale's Linux running: Windows stops a Linux that no program outside of it uses, whatever runs inside.
# If devices may connect, it also leads their ports to that Linux, whose address changes with each start.
$env:WSL_UTF8 = '1'
$devices = (Get-Content (Join-Path $PSScriptRoot 'devices.txt') -TotalCount 1) -eq 'yes'
$log = Join-Path $PSScriptRoot 'start.log'
function Write-Log([string]$text) { Add-Content -Path $log -Encoding ASCII -Value "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') $text" }
# What a command in Linux answers, or nothing: a Linux that is just starting or stopping can fail, or not answer at all.
function Get-FromLinux([string[]]$command) {
    $out = Join-Path $PSScriptRoot 'answer.txt'
    $asked = Start-Process wsl.exe -ArgumentList (@('-d', 'Tracegale', '-u', 'root', '--exec') + $command) -NoNewWindow -PassThru -RedirectStandardOutput $out
    $null = $asked.Handle
    if (-not $asked.WaitForExit(30000)) { $asked.Kill(); return '' }
    if ($asked.ExitCode -ne 0) { return '' }
    "$(Get-Content $out -TotalCount 1)".Trim()
}
Set-Content -Path $log -Encoding ASCII -Value "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') started"
$keeper = $null
$known = $false
while ($true) {
    if (-not $keeper -or $keeper.HasExited) {
        if ($keeper) { Write-Log 'Linux stopped' }
        $keeper = Start-Process wsl.exe -ArgumentList '-d', 'Tracegale', '-u', 'root', '--exec', 'sleep', 'infinity' -NoNewWindow -PassThru
        $known = $false
    }
    if ($devices -and -not $known) {
        # Asked until it has both. Right after a start, the network may not be there yet.
        $mode = Get-FromLinux 'wslinfo', '--networking-mode'
        $address = (Get-FromLinux 'hostname', '-I').Split(' ')[0]
        if ($mode -eq 'nat' -and $address -match '^[0-9.]+$') {
            foreach ($port in 8443, 8883) { $null = & netsh.exe interface portproxy add v4tov4 listenaddress=0.0.0.0 listenport=$port connectaddress=$address connectport=$port }
            $known = $true
        } elseif ($mode -and $mode -ne 'nat') {
            foreach ($port in 8443, 8883) { $null = & netsh.exe interface portproxy delete v4tov4 listenaddress=0.0.0.0 listenport=$port }
            $known = $true
        }
        Write-Log "network '$mode', address '$address'"
    }
    Start-Sleep -Seconds 5
}
'@
    Set-Content -Path (Join-Path $folder 'uninstall.ps1') -Encoding ASCII -Value @'
# Removes Tracegale from this PC, with all its data. Run it in PowerShell opened as administrator.
$answer = Read-Host 'This deletes Tracegale, its devices and its backups from this PC. Type delete to go on'
if ($answer -ne 'delete') { Write-Host 'Nothing was changed.'; return }
Stop-ScheduledTask -TaskName Tracegale -ErrorAction SilentlyContinue
Unregister-ScheduledTask -TaskName Tracegale -Confirm:$false -ErrorAction SilentlyContinue
foreach ($port in 8443, 8883) { $null = & netsh.exe interface portproxy delete v4tov4 listenaddress=0.0.0.0 listenport=$port }
Remove-NetFirewallRule -Name Tracegale -ErrorAction SilentlyContinue
if (Get-Command Remove-NetFirewallHyperVRule -ErrorAction SilentlyContinue) { Remove-NetFirewallHyperVRule -Name Tracegale -ErrorAction SilentlyContinue }
& wsl.exe --unregister Tracegale
Remove-Item -Recurse -Force $PSScriptRoot
Write-Host 'Tracegale is gone from this PC.'
'@
    if ($devices) {
        Remove-NetFirewallRule -Name Tracegale -ErrorAction SilentlyContinue
        $null = New-NetFirewallRule -Name Tracegale -DisplayName 'Tracegale devices' -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8443, 8883 -RemoteAddress LocalSubnet
        # For someone whose Linux shares Windows' network, Windows has a second firewall.
        if (Get-Command New-NetFirewallHyperVRule -ErrorAction SilentlyContinue) {
            Remove-NetFirewallHyperVRule -Name Tracegale -ErrorAction SilentlyContinue
            $null = New-NetFirewallHyperVRule -Name Tracegale -DisplayName 'Tracegale devices' -Direction Inbound -Action Allow -Protocol TCP -LocalPorts 8443, 8883 -VMCreatorId '{40E0AC32-46A5-438A-A0B2-2B479E8F2E90}' -ErrorAction SilentlyContinue
        }
    } else {
        Remove-NetFirewallRule -Name Tracegale -ErrorAction SilentlyContinue
        if (Get-Command Remove-NetFirewallHyperVRule -ErrorAction SilentlyContinue) { Remove-NetFirewallHyperVRule -Name Tracegale -ErrorAction SilentlyContinue }
        foreach ($port in 8443, 8883) { $null = Invoke-Quiet 'netsh.exe' @('interface', 'portproxy', 'delete', 'v4tov4', 'listenaddress=0.0.0.0', "listenport=$port") }
    }
    $action = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument "-NoProfile -NonInteractive -ExecutionPolicy Bypass -File `"$(Join-Path $folder 'start.ps1')`""
    $user = [Security.Principal.WindowsIdentity]::GetCurrent().Name
    # S4U: with Windows, also before anyone signs in, without a window and without keeping a password. A Linux belongs to one user.
    $principal = New-ScheduledTaskPrincipal -UserId $user -LogonType S4U -RunLevel Highest
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) -RestartCount 10 -RestartInterval (New-TimeSpan -Minutes 1)
    Stop-ScheduledTask -TaskName Tracegale -ErrorAction SilentlyContinue
    $null = Register-ScheduledTask -TaskName Tracegale -Description 'Keeps the Tracegale server running.' -Action $action -Principal $principal -Settings $settings -Trigger (New-ScheduledTaskTrigger -AtStartup) -Force
    Start-ScheduledTask -TaskName Tracegale
    Write-Step 'Starts with Windows'

    $code = (Invoke-Quiet 'wsl.exe' @('-d', $linux, '-u', 'root', '--', 'sh', '-c', 'cd /opt/tracegale && docker compose exec -T server /tracegale setup-code')).Text -split "`r?`n" |
        Where-Object { $_ -match '^([a-z0-9]{4}-)+[a-z0-9]{4}$' } | Select-Object -First 1
    Write-Host ''
    Write-Host 'Tracegale is running.' -ForegroundColor White
    Write-Host ''
    Write-Host '  Web app   https://localhost:8444'
    if ($code) { Write-Host "  Code      $code   for your first account; it works once, for an hour" }
    if ($devices) { Write-Host "  Devices   $address, ports 8443 (HTTPS) and 8883 (MQTT)" }
    Write-Host ''
    Write-Host 'Your browser will warn about the certificate, since the server makes its own. Continue to the site.'
    if ($devices) { Write-Host "Devices remember $address. Give this PC a fixed address in your router, so that they find it again." }
    if ((Invoke-Quiet 'wsl.exe' @('-d', $linux, '-u', 'root', '--', 'test', '-f', '/opt/tracegale/tracegale-backup.key')).Ok) {
        Write-Host ''
        Write-Host 'One thing left: the backup key. ' -ForegroundColor White -NoNewline
        Write-Host 'Without it, no backup can be restored.'
        Write-Host 'Copy what the first line shows into your password manager, then run the second:'
        Write-Host '    wsl -d Tracegale -u root cat /opt/tracegale/tracegale-backup.key'
        Write-Host '    wsl -d Tracegale -u root rm /opt/tracegale/tracegale-backup.key'
    }
}

try { Install-Tracegale } catch { Write-Host ''; Write-Host $_.Exception.Message -ForegroundColor Red }
