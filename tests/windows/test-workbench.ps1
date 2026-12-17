# A synthetic UI smoke, not verification of real model accounts or native IME.
param([Parameter(Mandatory)][string]$Exe,[string]$Python="python.exe")
$ErrorActionPreference="Stop"
$binary=(Resolve-Path $Exe).Path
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
    YCODE_WORKTREES_DIR=(Join-Path $work "worktrees")
    YCODE_TRASH_DIR=(Join-Path $work "trash")
    YCODE_SELFTEST=$project
    YCODE_SELFTEST_TIMEOUT="100"
    YCODE_SHOT_DIR=$shots
    YCODE_AGENT="mock"
    YCODE_NO_TRAY="1"
    YCODE_UPDATE="off"
}
$saved=@{}
try {
    foreach ($key in $settings.Keys) {
        $saved[$key]=[Environment]::GetEnvironmentVariable($key,"Process")
        [Environment]::SetEnvironmentVariable($key,$settings[$key],"Process")
    }
    $out=Join-Path $work "stdout.txt"
    $err=Join-Path $work "stderr.txt"
    $p=Start-Process -FilePath $binary -RedirectStandardOutput $out -RedirectStandardError $err -PassThru
    if (-not $p.WaitForExit(115000)) {
        Stop-Process -Id $p.Id
        throw "Synthetic workbench did not finish; logs: $work"
    }
    if ($p.ExitCode -or -not (Select-String -SimpleMatch "selftest: passed" -Path $out,$err -Quiet)) {
        Get-Content $out,$err | Select-Object -Last 30
        throw "Synthetic workbench did not pass; logs: $work"
    }
    Write-Output "Synthetic workbench self-test passed; review logs and captures in $work"
} finally {
    foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key,$saved[$key],"Process") }
}
