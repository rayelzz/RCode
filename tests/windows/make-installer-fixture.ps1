# Compile the production DEV installer with one Windows inbox executable as an
# ephemeral fixture. This does not build, sign, package or exercise real RCode.
param([Parameter(Mandatory)][string]$BuildDir)
$ErrorActionPreference = "Stop"
if ($env:GITHUB_ACTIONS -ne "true" -or $env:RUNNER_ENVIRONMENT -ne "github-hosted") {
    throw "Use this packaging fixture only on a fresh GitHub-hosted Windows runner."
}
$null = New-Item -ItemType Directory -Path $BuildDir
$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Identity = Join-Path $BuildDir "identity.nsh"
$Files = Join-Path $BuildDir "files.nsh"
$Unfiles = Join-Path $BuildDir "unfiles.nsh"
$Fixture = Join-Path $BuildDir "rcode-dev.exe"
$Setup = Join-Path $BuildDir "rcode-dev-0.0.0-fixture-windows-x64-setup.exe"

Copy-Item -LiteralPath "$env:SystemRoot\System32\ping.exe" -Destination $Fixture
@'
!define PRODUCT_CHANNEL "dev"
!define PRODUCT_NAME "RCode DEV"
!define PRODUCT_ID "com.rayelzz.rcode.dev"
!define PRODUCT_EXE "rcode-dev.exe"
!define PRODUCT_STEM "rcode-dev"
!define PRODUCT_FOLDER "RCode DEV"
!define PRODUCT_RUN "rcode-dev-tray"
!define PRODUCT_PROFILE ".rcode-dev"
!define PRODUCT_VERSION "0.0.0-fixture"
!define PRODUCT_NUMVERSION "0.0.0"
'@ | Set-Content -LiteralPath $Identity -Encoding UTF8
@('SetOutPath "$INSTDIR"', ('File "' + $Fixture + '"')) |
    Set-Content -LiteralPath $Files -Encoding UTF8
'Delete "$INSTDIR\rcode-dev.exe"' | Set-Content -LiteralPath $Unfiles -Encoding UTF8
$makensis = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source
if (-not $makensis) {
    $makensis = @("${env:ProgramFiles(x86)}\NSIS\makensis.exe", "$env:ProgramFiles\NSIS\makensis.exe") |
        Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}
if (-not $makensis) { throw "makensis.exe not found" }
& $makensis /V2 /INPUTCHARSET UTF8 "/DIDENTITY=$Identity" "/DFILES=$Files" "/DUNFILES=$Unfiles" "/DOUT=$Setup" (Join-Path $Root "packaging\windows\rcode-dev.nsi")
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $Setup)) { throw "DEV NSIS fixture build failed" }
