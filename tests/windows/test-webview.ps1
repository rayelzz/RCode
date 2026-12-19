# 仅使用临时 DEV 数据，核对后台 WebView2 执行脚本、量高和出图。
param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference = 'Stop'
$exePath=(Resolve-Path -LiteralPath $Exe).Path
if ([IO.Path]::GetFileName($exePath) -ne 'rcode-dev.exe') { throw 'Only RCode DEV may run this test' }
$work=Join-Path ([IO.Path]::GetTempPath()) ("RCode Web 测试 " + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
try {
    foreach ($theme in 'light','dark') {
        $info=[Diagnostics.ProcessStartInfo]::new($exePath,"--html-preview 480 $theme")
        $info.UseShellExecute=$false
        $info.RedirectStandardInput=$info.RedirectStandardOutput=$true
        $info.StandardInputEncoding=$info.StandardOutputEncoding=[Text.UTF8Encoding]::new($false)
        $info.EnvironmentVariables['RCODE_DATA_DIR']=$work
        $info.EnvironmentVariables['YCODE_UPDATE']='off'
        $p=[Diagnostics.Process]::Start($info)
        $reader=$p.StandardOutput.ReadToEndAsync()
        $p.StandardInput.Write('<!doctype html><body style="margin:0"><button onclick="document.body.style.height=''314px''">测试</button><script>document.querySelector("button").click()</script></body>')
        $p.StandardInput.Close()
        if (!$p.WaitForExit(35000)) { $p.Kill(); throw "Timed out in $theme" }
        if ($p.ExitCode) { throw "Windows preview failed with code $($p.ExitCode) in $theme. Check WebView2 Runtime." }
        $result=$reader.GetAwaiter().GetResult() | ConvertFrom-Json
        $png=[Convert]::FromBase64String($result.png)
        if ($png.Length -lt 100 -or $png[0] -ne 137 -or $png[1] -ne 80 -or $result.capturedHeight -lt 310) { throw 'Invalid PNG or interactive page height' }
        Write-Output "$theme preview OK, height $($result.capturedHeight), PNG $($png.Length)"
    }
} finally { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
