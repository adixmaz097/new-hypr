param(
    [string]$TaskName = "MouseSearchEngine"
)

Stop-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue
Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false -ErrorAction SilentlyContinue
Get-Process -Name "mouse" -ErrorAction SilentlyContinue | Stop-Process -Force

Write-Host "[Mouse] Background task '$TaskName' stopped and unregistered." -ForegroundColor Yellow
