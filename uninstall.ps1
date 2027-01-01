#Requires -Version 5.1
<#
.SYNOPSIS
    Per-user uninstaller for Blood Browser.
#>
[CmdletBinding()]
param(
    [string]$InstallDir = "$env:LOCALAPPDATA\Programs\BloodBrowser"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

Write-Host "Uninstalling Blood Browser..." -ForegroundColor Yellow

# Remove shortcuts
$startLink = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\Blood Browser.lnk"
$desktopLink = Join-Path ([Environment]::GetFolderPath("Desktop")) "Blood Browser.lnk"
Remove-Item $startLink -Force -ErrorAction SilentlyContinue
Remove-Item $desktopLink -Force -ErrorAction SilentlyContinue

# Remove Uninstall registry entry
$regPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\BloodBrowser"
Remove-Item -Path $regPath -Recurse -Force -ErrorAction SilentlyContinue

# Remove from user PATH
$envKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey("Environment", $true)
$rawPath = [string]$envKey.GetValue("Path", "", [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
$parts = @($rawPath -split ';' | Where-Object {
    $_ -and $_.Trim() -ne "" -and -not $_.TrimEnd('\').Equals($InstallDir.TrimEnd('\'), [System.StringComparison]::OrdinalIgnoreCase)
})
$envKey.SetValue("Path", ($parts -join ';'), [Microsoft.Win32.RegistryValueKind]::ExpandString)
$envKey.Close()

# Remove install directory
if (Test-Path $InstallDir) {
    Remove-Item -Recurse -Force $InstallDir -ErrorAction SilentlyContinue
}

Write-Host "Blood Browser has been uninstalled." -ForegroundColor Green
