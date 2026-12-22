# A synthetic UI smoke, not verification of real model accounts or native IME.
param([Parameter(Mandatory)][string]$Exe,[string]$Python="python.exe")
$ErrorActionPreference="Stop"
$binary=(Resolve-Path $Exe).Path
if ([IO.Path]::GetFileName($binary) -ne 'rcode-dev.exe') { throw 'Use RCode DEV only' }
$pythonExe=(Get-Command $Python -ErrorAction Stop).Source
$repo=(Resolve-Path "$PSScriptRoot/../..").Path
$work=Join-Path ([IO.Path]::GetTempPath()) ("RCode QA " + [guid]::NewGuid())
$project=Join-Path $work "中文 示例项目"
$data=Join-Path $work "isolated-data"
$shots=Join-Path $work "shots"
New-Item -ItemType Directory -Path $project,$data,$shots | Out-Null
Set-Content -Encoding utf8 -LiteralPath "$project/README.md" -Value "# synthetic Windows fixture"
git -C $project init --quiet
if ($LASTEXITCODE) { throw "git init failed" }
git -C $project add README.md
git -C $project -c user.name="RCode Fixture" -c user.email=fixture@example.invalid commit --quiet -m fixture
if ($LASTEXITCODE) { throw "fixture commit failed" }
@(
    @{id="mock"; name="Mock ACP";command=$pythonExe;args=@("-I","$repo/tests/mock_acp.py")},
    @{id="mock-claude";name="Mock Claude";command=$pythonExe;driver="claude";args=@("-I","$repo/tests/mock_claude.py")},
    @{id="mock-codex";name="Mock Codex";command=$pythonExe;driver="codex";args=@("-I","$repo/tests/mock_codex.py")}
) | ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8NoBOM -LiteralPath "$data/agents.json"

$settings=@{
    RCODE_DATA_DIR=$data
    RCODE_WORKTREES_DIR=(Join-Path $work "worktrees")
    RCODE_TRASH_DIR=(Join-Path $work "trash")
    RCODE_SELFTEST=$project
    RCODE_SELFTEST_TIMEOUT="100"
    RCODE_SHOT_DIR=$shots
    RCODE_AGENT="mock"
    RCODE_NO_TRAY="1"
    RCODE_SELFTEST_FILE="README.md"
    RCODE_SELFTEST_LAYOUTBENCH="1"
    RCODE_SELFTEST_DOCK=$null
    RCODE_SELFTEST_REUSE=$null
    RCODE_WINDOW="1400x900"
    RCODE_UPDATE="off"
}
$saved=@{}
try {
    foreach ($key in $settings.Keys) {
        $saved[$key]=[Environment]::GetEnvironmentVariable($key,"Process")
        [Environment]::SetEnvironmentVariable($key,$settings[$key],"Process")
    }
    function Invoke-WorkbenchScenario([string]$scenario,[string[]]$expected) {
        $out=Join-Path $work "$scenario-out.txt"
        $err=Join-Path $work "$scenario-err.txt"
        $p=Start-Process -FilePath $binary -RedirectStandardOutput $out -RedirectStandardError $err -PassThru
        if (-not $p.WaitForExit(115000)) {
            $p.Kill()
            throw "$scenario 超时，日志保留在 $work"
        }
        $log=Get-Content $out,$err
        if ($p.ExitCode -or -not ($log | Select-String -SimpleMatch "selftest: passed" -Quiet)) {
            $log | Select-Object -Last 30
            throw "$scenario 执行失败，日志保留在 $work"
        }
        foreach ($line in $expected) {
            if (-not ($log | Select-String -SimpleMatch $line -Quiet)) { throw "$scenario 未通过 $line" }
        }
    }
    Invoke-WorkbenchScenario 'layout' @('layoutbench page=1 file=1 views=1 closed=1 back=1 floats=1 order=1 drag=1 folds=1 changes=1')
    Remove-Item Env:\RCODE_SELFTEST_LAYOUTBENCH
    $env:RCODE_SELFTEST_REUSE='1'
    $env:RCODE_WINDOW='1100x600'
    $env:RCODE_SELFTEST_DOCK=(New-Item -ItemType Directory -Path (Join-Path $work 'dock')).FullName
    Invoke-WorkbenchScenario 'dock' @(
        'dock made=1 rail=1 virt=1 card=1 moved=1',
        'dock bottom open=1 all=1 kept=1 card=1 shut=1 input=1',
        'card_below=1',
        'dock bottom menu open=1 away=1 picked=1',
        'dock pictures found=1 bytes=1 initials=1 again=1'
    )
    Write-Output "工作台、分栏和 Dock 通过，截图与记录保留在 $work"
} finally {
    foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key,$saved[$key],"Process") }
}
