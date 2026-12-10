# MynouPAD PC Bridge - install / uninstall (current user, no admin needed)
#
#   Install  : powershell -ExecutionPolicy Bypass -File install.ps1
#   Uninstall: powershell -ExecutionPolicy Bypass -File install.ps1 -Uninstall
#
# Creates "MynouPAD Bridge" in your Startup folder so the bridge starts at every logon,
# and starts it right away. Uses MynouPAD-Bridge.exe if it sits next to this script,
# otherwise pythonw.exe + sync_volume.py (run "pip install -r requirements.txt" first).

param([switch]$Uninstall)

$ErrorActionPreference = 'Stop'
$here    = Split-Path -Parent $MyInvocation.MyCommand.Path
$startup = [Environment]::GetFolderPath('Startup')
$link    = Join-Path $startup 'MynouPAD Bridge.lnk'

function Stop-Bridge {
    Get-Process -Name 'MynouPAD-Bridge' -ErrorAction SilentlyContinue | Stop-Process -Force
    Get-CimInstance Win32_Process -Filter "Name='pythonw.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.CommandLine -like '*sync_volume.py*' } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
}

if ($Uninstall) {
    Stop-Bridge
    Remove-Item $link -ErrorAction SilentlyContinue
    Write-Host 'MynouPAD Bridge removed from startup.'
    exit 0
}

$exe = Join-Path $here 'MynouPAD-Bridge.exe'
if (Test-Path $exe) {
    $target = $exe
    $arguments = ''
} else {
    $pyw = Get-Command pythonw.exe -ErrorAction SilentlyContinue
    if (-not $pyw) {
        Write-Error 'MynouPAD-Bridge.exe not found and pythonw.exe is not on PATH. Install Python 3 or download the .exe.'
        exit 1
    }
    $target = $pyw.Source
    $arguments = '"' + (Join-Path $here 'sync_volume.py') + '"'
}

$shell = New-Object -ComObject WScript.Shell
$sc = $shell.CreateShortcut($link)
$sc.TargetPath = $target
$sc.Arguments = $arguments
$sc.WorkingDirectory = $here
$sc.WindowStyle = 7          # minimized
$sc.Description = 'MynouPAD PC volume bridge'
$sc.Save()

Stop-Bridge
if ($arguments) { Start-Process -FilePath $target -ArgumentList $arguments -WorkingDirectory $here }
else            { Start-Process -FilePath $target -WorkingDirectory $here }

Write-Host "MynouPAD Bridge installed: it starts at every logon (shortcut: $link)."
Write-Host "Log: $env:LOCALAPPDATA\MynouPAD\bridge.log"
