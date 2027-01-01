#Requires -Version 5.1
<#
.SYNOPSIS
    Per-user, zero-UAC Windows installer for Blood Browser.
.DESCRIPTION
    Installs Blood Browser to %LOCALAPPDATA%\Programs\BloodBrowser, verifies
    SHA-256 against SHA256SUMS.txt, creates Start Menu and Desktop shortcuts
    with the Blood Browser icon, adds the install directory to user PATH, and
    registers an Uninstall entry in Windows Settings -> Apps.
#>
[CmdletBinding()]
param(
    [string]$Version = "v1.0.0",
    [string]$Repo = "prafulaa/blood-browser",
    [string]$InstallDir = "$env:LOCALAPPDATA\Programs\BloodBrowser",
    [switch]$NoDesktopShortcut,
    [switch]$NoPathUpdate,
    [switch]$Local
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

Write-Host ""
Write-Host "  Blood Browser Installer ($Version)" -ForegroundColor Red
Write-Host "  Installing to: $InstallDir" -ForegroundColor Gray
Write-Host ""

$nativeDir = Join-Path $InstallDir "native"
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
New-Item -ItemType Directory -Force -Path $nativeDir | Out-Null

$exeDest = Join-Path $InstallDir "blood-browser.exe"
$icoDest = Join-Path $nativeDir "app.ico"
$uninstDest = Join-Path $InstallDir "uninstall.ps1"

if ($Local) {
    $srcDir = $PSScriptRoot
    Copy-Item (Join-Path $srcDir "blood-browser.exe") $exeDest -Force
    if (Test-Path (Join-Path $srcDir "native\app.ico")) {
        Copy-Item (Join-Path $srcDir "native\app.ico") $icoDest -Force
    }
    if (Test-Path (Join-Path $srcDir "uninstall.ps1")) {
        Copy-Item (Join-Path $srcDir "uninstall.ps1") $uninstDest -Force
    }
    Write-Host "[ok] Installed from local files." -ForegroundColor Green
} else {
    $base = "https://github.com/$Repo/releases/download/$Version"
    $tmp = Join-Path $env:TEMP ("blood-browser-install-" + [Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Force -Path $tmp | Out-Null
    try {
        $exeTmp = Join-Path $tmp "blood-browser.exe"
        $sumTmp = Join-Path $tmp "SHA256SUMS.txt"

        Write-Host "[1/4] Downloading blood-browser.exe..." -ForegroundColor Cyan
        Invoke-WebRequest -Uri "$base/blood-browser.exe" -OutFile $exeTmp -UseBasicParsing
        Invoke-WebRequest -Uri "$base/SHA256SUMS.txt" -OutFile $sumTmp -UseBasicParsing

        Write-Host "[2/4] Verifying SHA-256 checksum..." -ForegroundColor Cyan
        $expectedLine = (Get-Content $sumTmp | Where-Object { $_ -match "blood-browser\.exe" } | Select-Object -First 1)
        if (-not $expectedLine) { throw "SHA256SUMS.txt does not contain blood-browser.exe" }
        $expected = ($expectedLine -split '\s+')[0].Trim().ToLower()
        $actual = (Get-FileHash $exeTmp -Algorithm SHA256).Hash.ToLower()
        if ($actual -ne $expected) {
            throw "SHA-256 mismatch! Expected $expected, got $actual"
        }
        Write-Host "      Verified: $actual" -ForegroundColor Green

        Copy-Item $exeTmp $exeDest -Force
        try {
            Invoke-WebRequest -Uri "https://raw.githubusercontent.com/$Repo/main/native/app.ico" -OutFile $icoDest -UseBasicParsing
        } catch {
            Write-Host "      (Optional icon download skipped)" -ForegroundColor DarkGray
        }
        try {
            Invoke-WebRequest -Uri "https://raw.githubusercontent.com/$Repo/main/uninstall.ps1" -OutFile $uninstDest -UseBasicParsing
        } catch {
            Write-Host "      (Optional uninstaller download skipped)" -ForegroundColor DarkGray
        }
    } finally {
        Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
    }
}

Write-Host "[3/4] Creating shortcuts and registering app..." -ForegroundColor Cyan
$wsh = New-Object -ComObject WScript.Shell
$startMenuDir = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$startLink = Join-Path $startMenuDir "Blood Browser.lnk"
$sc = $wsh.CreateShortcut($startLink)
$sc.TargetPath = $exeDest
$sc.WorkingDirectory = $InstallDir
if (Test-Path $icoDest) { $sc.IconLocation = "$icoDest,0" }
$sc.Description = "Blood Browser - Fast Zero-Ad Native Browser"
$sc.Save()

if (-not $NoDesktopShortcut) {
    $desktopLink = Join-Path ([Environment]::GetFolderPath("Desktop")) "Blood Browser.lnk"
    $dsc = $wsh.CreateShortcut($desktopLink)
    $dsc.TargetPath = $exeDest
    $dsc.WorkingDirectory = $InstallDir
    if (Test-Path $icoDest) { $dsc.IconLocation = "$icoDest,0" }
    $dsc.Description = "Blood Browser - Fast Zero-Ad Native Browser"
    $dsc.Save()
}

# Register in Windows Settings -> Apps (per-user, no UAC)
$regPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\BloodBrowser"
New-Item -Path $regPath -Force | Out-Null
Set-ItemProperty -Path $regPath -Name "DisplayName" -Value "Blood Browser"
Set-ItemProperty -Path $regPath -Name "DisplayVersion" -Value ($Version.TrimStart('v'))
Set-ItemProperty -Path $regPath -Name "Publisher" -Value "Blood Browser"
Set-ItemProperty -Path $regPath -Name "InstallLocation" -Value $InstallDir
if (Test-Path $icoDest) {
    Set-ItemProperty -Path $regPath -Name "DisplayIcon" -Value "$icoDest,0"
}
Set-ItemProperty -Path $regPath -Name "UninstallString" -Value "powershell -NoProfile -ExecutionPolicy Bypass -File `"$uninstDest`""
Set-ItemProperty -Path $regPath -Name "NoModify" -Value 1 -Type DWord
Set-ItemProperty -Path $regPath -Name "NoRepair" -Value 1 -Type DWord

Write-Host "[4/4] Updating user PATH..." -ForegroundColor Cyan
if (-not $NoPathUpdate) {
    $envKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey("Environment", $true)
    $rawPath = [string]$envKey.GetValue("Path", "", [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
    $parts = @($rawPath -split ';' | Where-Object { $_ -and $_.Trim() -ne "" })
    if (-not ($parts | Where-Object { $_.TrimEnd('\').Equals($InstallDir.TrimEnd('\'), [System.StringComparison]::OrdinalIgnoreCase) })) {
        $parts += $InstallDir
        $envKey.SetValue("Path", ($parts -join ';'), [Microsoft.Win32.RegistryValueKind]::ExpandString)
    }
    $envKey.Close()
}

Write-Host ""
Write-Host "  Blood Browser installed successfully!" -ForegroundColor Green
Write-Host "  Launch from Start Menu, Desktop shortcut, or run: blood-browser" -ForegroundColor Gray
Write-Host ""
