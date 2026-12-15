param(
    [int]$Port = 8080,
    [string]$TaskName = "MouseSearchEngine"
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ExePath  = Join-Path $RepoRoot "mouse.exe"

if (-not (Test-Path $ExePath)) {
    Write-Host "[Mouse] Compiling mouse.exe with MinGW g++..." -ForegroundColor Cyan
    Push-Location $RepoRoot
    g++ -std=c++20 -O3 -mpopcnt -Iinclude src/main.cpp -lws2_32 -o mouse.exe
    Pop-Location
}

$Action   = New-ScheduledTaskAction -Execute $ExePath -Argument "--cluster --port $Port" -WorkingDirectory $RepoRoot
$Trigger  = New-ScheduledTaskTrigger -AtLogOn
$Settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -RestartCount 3 -RestartInterval (New-TimeSpan -Minutes 1) -ExecutionTimeLimit ([TimeSpan]::Zero)

Register-ScheduledTask -TaskName $TaskName -Action $Action -Trigger $Trigger -Settings $Settings -Description "Mouse Lightweight C++20 P2P & Intranet Search Engine" -Force | Out-Null
Start-ScheduledTask -TaskName $TaskName

Write-Host "================================================================" -ForegroundColor Green
Write-Host " Mouse Search Engine installed & started in background!" -ForegroundColor Green
Write-Host " Task Name : $TaskName (Auto-starts at Windows login)"
Write-Host " Web UI    : http://localhost:$Port"
Write-Host " Stop/Del  : powershell -ExecutionPolicy Bypass -File packaging\uninstall-windows-service.ps1"
Write-Host "================================================================" -ForegroundColor Green
