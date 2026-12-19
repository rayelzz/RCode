# This script deliberately creates fake stable entries in the current user.
# It is intended for a fresh hosted runner, never a real RCode profile.
param([Parameter(Mandatory)][string]$BuildDir, [switch]$InstallerOnly)
$ErrorActionPreference = "Stop"
if ($env:GITHUB_ACTIONS -ne "true" -or $env:RUNNER_ENVIRONMENT -ne "github-hosted") {
    throw "Use this smoke test only on a fresh GitHub-hosted Windows runner."
}
if ($env:PROCESSOR_ARCHITECTURE -ne "AMD64") { throw "Expected an x64 runner" }
$install = Join-Path $env:LOCALAPPDATA "Programs\RCode DEV"
$stableInstall = Join-Path $env:LOCALAPPDATA "Programs\rcode"
$profileDir = Join-Path $env:USERPROFILE ".rcode-dev"
$stableProfile = Join-Path $env:USERPROFILE ".rcode"
$arp = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall'
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
foreach ($p in @($install,$stableInstall,$profileDir,$stableProfile,"$arp\rcode","$arp\rcode-dev")) {
    if (Test-Path -LiteralPath $p) { throw "Runner not clean: $p" }
}
$f = @(Get-ChildItem "$BuildDir/rcode-dev-*-windows-x64-setup.exe" -File)
if ($f.Count -ne 1) { throw "Need exactly one DEV setup" }
$setup = $f[0].FullName
if (-not $InstallerOnly) {
    $z = @(Get-ChildItem "$BuildDir/rcode-dev-*-windows-x64.zip" -File)
    if ($z.Count -ne 1) { throw "Need exactly one DEV ZIP" }
    $zip = $z[0].FullName
}

function Check([bool]$ok, [string]$why) {
    if (-not $ok) { throw $why }
}
function Execute([string]$file, [string]$arguments) {
    $name = Split-Path -Leaf $file
    Write-Host "Run $name $arguments"
    if ($name -eq "uninstall.exe") {
        # Let normal NSIS uninstaller staging and its child complete together.
        $process = Start-Process -PassThru -Wait -FilePath $file -ArgumentList $arguments
    } else {
        $process = Start-Process -PassThru -FilePath $file -ArgumentList $arguments
        if (-not $process.WaitForExit(30000)) {
            $process.Kill()
            throw "$name did not return within 30 seconds: $arguments"
        }
    }
    Write-Host "Exit $($process.ExitCode)"
    return $process.ExitCode
}

$work = Join-Path $env:RUNNER_TEMP ("RCode-DEV fixture " + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work,$stableInstall,$stableProfile,"$arp\rcode",$run -Force | Out-Null
Set-Content -LiteralPath "$stableInstall\sentinel.txt" -Value "stable files remain"
Set-Content -LiteralPath "$stableProfile\sentinel.txt" -Value "stable data remains"
Set-ItemProperty -Path "$arp\rcode" -Name InstallLocation -Value $stableInstall
Set-ItemProperty -Path $run -Name rcode-tray -Value "stable run entry"
$stableImage = Join-Path $stableInstall "rcode.exe"
Copy-Item "$env:SystemRoot\System32\ping.exe" $stableImage
$stable = Start-Process -PassThru -FilePath $stableImage -ArgumentList "-t 127.0.0.1" -WindowStyle Hidden
try {
    Check ((Execute $setup "/S /D=$stableInstall") -eq 6) "Installer accepted a stable install location"
    # A valid fresh install must not require the DEV directory or a marker.
    # A deliberately unowned path must be rejected, never cleaned or changed.
    New-Item -ItemType Directory -Path $install | Out-Null
    Set-Content -LiteralPath "$install\sentinel.txt" -Value "unowned files remain"
    Check ((Execute $setup "/S") -eq 6) "Installer accepted an unowned directory"
    Check ((Get-Content -LiteralPath "$install\sentinel.txt") -eq "unowned files remain") "Unowned files changed"
    Check (-not (Test-Path -LiteralPath "$install\rcode-dev.exe")) "Installer wrote files into the unowned directory"
    Remove-Item -LiteralPath "$install\sentinel.txt"
    Remove-Item -LiteralPath $install

    Set-Content -LiteralPath $install -Value "ordinary file remains"
    Check ((Execute $setup "/S") -eq 6) "Installer accepted an ordinary file as its directory"
    Check ((Get-Content -LiteralPath $install) -eq "ordinary file remains") "Ordinary file changed"
    Remove-Item -LiteralPath $install

    New-Item -ItemType Junction -Path $install -Target $stableInstall | Out-Null
    try {
        Check ((Execute $setup "/S") -eq 6) "Installer accepted a redirected target"
        Check ((Get-Content -LiteralPath "$stableInstall\sentinel.txt") -eq "stable files remain") "Junction target changed"
        Check (-not (Test-Path -LiteralPath "$stableInstall\rcode-dev.exe")) "Installer followed the install junction"
    } finally {
        # Delete the junction only, not the directory it points to.
        [System.IO.Directory]::Delete($install)
    }

    Check (-not (Test-Path -LiteralPath $install)) "Fixture did not return to a clean install path"
    Check ((Execute $setup "/S") -eq 0) "Clean install rejected an absent target"
    Check (Test-Path -LiteralPath "$install\rcode-dev.exe") "Missing DEV executable"
    Check ((Get-ItemPropertyValue "$arp\rcode-dev" DisplayName) -eq "RCode DEV") "Wrong DEV install registration"

    if (-not $InstallerOnly) {
        Check ((Execute "$install\rcode-dev.exe" "--windows-check-updater") -eq 0) "DEV 安装目录未被识别"
        $env:RCODE_DATA_DIR = $stableProfile
        Check ((Execute "$install\rcode-dev.exe" "--windows-check-channel") -eq 2) "DEV accepted stable profile"
        $fakeAlias = Join-Path $work "data alias"
        New-Item -ItemType Junction -Path $fakeAlias -Target $stableProfile | Out-Null
        $env:RCODE_DATA_DIR = $fakeAlias
        Check ((Execute "$install\rcode-dev.exe" "--windows-check-channel") -eq 2) "DEV accepted redirected profile"
        $env:RCODE_DATA_DIR = Join-Path $work "工作区 data"
        Check ((Execute "$install\rcode-dev.exe" "--windows-check-channel") -eq 0) "DEV rejected an isolated folder"
        Remove-Item Env:\RCODE_DATA_DIR
        Expand-Archive -LiteralPath $zip -DestinationPath "$work\ZIP"
        Check ((Execute "$work\ZIP\rcode-dev.exe" "--windows-check-channel") -eq 0) "Unpacked DEV cannot start"
        Check ((Execute "$work\ZIP\rcode-dev.exe" "--windows-check-updater") -eq 2) "便携版不能接受自动安装"
        Copy-Item "$install\.rcode-product" "$work\ZIP\.rcode-product"
        Check ((Execute "$work\ZIP\rcode-dev.exe" "--windows-check-updater") -eq 2) "复制安装标记不能使便携版变为安装版"
    }

    New-Item -ItemType Directory -Path $profileDir | Out-Null
    Set-Content -LiteralPath "$profileDir\sentinel.txt" -Value "DEV data remains across upgrade and uninstall"
    $lock = [System.IO.File]::Open("$env:LOCALAPPDATA\rcode-dev.maintenance.lock",'OpenOrCreate','ReadWrite','ReadWrite')
    try {
        $lock.Lock(0,1)
        Check ((Execute $setup "/S") -eq 5) "Installer proceeded while DEV held the maintenance gate"
    } finally {
        $lock.Dispose()
    }
    Check ((Execute $setup "/S") -eq 0) "Manual upgrade failed"
    # 父进程持有同一把锁时，请求更新的安装器应等待它自行退出。
    $leasePath=Join-Path $env:LOCALAPPDATA 'rcode-dev.maintenance.lock'
    $signal=Join-Path $work 'waiting'
    $script=Join-Path $work 'parent.ps1'
    @'
param($mutex,$signal)
$lock=[IO.File]::Open($mutex,'OpenOrCreate','ReadWrite','ReadWrite')
$lock.Lock(0,1)
[IO.File]::WriteAllText($signal,'ok')
Start-Sleep -Seconds 3
$lock.Dispose()
'@ | Set-Content $script -Encoding utf8
    $parent=Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList "-NoProfile -File ""$script"" ""$leasePath"" ""$signal""" -PassThru
    try {
        $until=[DateTime]::UtcNow.AddSeconds(10)
        while (!(Test-Path $signal) -and !$parent.HasExited -and [DateTime]::UtcNow -lt $until) { Start-Sleep -Milliseconds 100 }
        Check (Test-Path $signal) "模拟后台未能持有维护锁"
        $env:RCODE_DEV_UPDATE_PARENT=[string]$parent.Id
        $env:RCODE_DEV_REOPEN='0'
        Check ((Execute $setup '/S') -eq 0) "安装器未能等待后台退出"
    } finally {
        Remove-Item -Path @('Env:\RCODE_DEV_UPDATE_PARENT','Env:\RCODE_DEV_REOPEN') -ErrorAction SilentlyContinue
        $parent.WaitForExit(5000) | Out-Null
    }
    Check (Test-Path -LiteralPath "$profileDir\sentinel.txt") "Upgrade lost DEV data"
    Check ((Execute "$install\uninstall.exe" "/S") -eq 0) "Silent uninstall failed"
    Check (-not (Test-Path -LiteralPath "$arp\rcode-dev")) "DEV registration remains"
    Check (Test-Path -LiteralPath "$profileDir\sentinel.txt") "Silent uninstall removed DEV data"
    Check ((Get-Content "$stableProfile\sentinel.txt") -eq "stable data remains") "Stable profile changed"
    Check ((Get-Content "$stableInstall\sentinel.txt") -eq "stable files remain") "Stable program folder changed"
    Check ((Get-ItemPropertyValue "$arp\rcode" InstallLocation) -eq $stableInstall) "Stable registration changed"
    Check ((Get-ItemPropertyValue $run rcode-tray) -eq "stable run entry") "Stable autostart changed"
    $stable.Refresh()
    Check (-not $stable.HasExited) "Stable process was stopped"
    if ($InstallerOnly) {
        Write-Output "DEV NSIS path/installer smoke passed with a fixture application; Windows Server runner, not a native Win11 GUI test."
    } else {
        Write-Output "DEV x64 Windows runner package smoke passed; not a native Win11 GUI result."
    }
} finally {
    $stable.Refresh()
    if (-not $stable.HasExited) { Stop-Process -Id $stable.Id }
    Remove-Item Env:\RCODE_DATA_DIR -ErrorAction SilentlyContinue
}
