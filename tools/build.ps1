param(
    [ValidateSet('HOST_A','STABLE_A','TARGET_B','ALL')][string]$Target = 'HOST_A',
    [string]$KeilRoot
)
$OutputEncoding = [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'keil-tools.ps1')
$keil = Find-KeilTools -KeilRoot $KeilRoot
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$projectDir = Join-Path $root 'MDK-ARM'
$logDir = Join-Path $projectDir 'BuildLogs'
New-Item -ItemType Directory -Path $logDir -Force | Out-Null
$jobs = @(
    @{Key='HOST_A'; Project='STM32ATE_REPORT_LIST_CONST64.uvprojx'; Target='HOST_A_REPORT_LIST_CONST64'; Stem='REPORT_LIST_CONST64'},
    @{Key='STABLE_A'; Project='STM32ATE_REPORT_SAVE_UI_CONST64.uvprojx'; Target='HOST_A_REPORT_SAVE_UI_CONST64'; Stem='REPORT_SAVE_UI_CONST64'},
    @{Key='TARGET_B'; Project='STM32ATE_TARGET_B.uvprojx'; Target='TARGET_B'; Stem='TARGET_B'}
)
if ($Target -ne 'ALL') { $jobs = @($jobs | Where-Object {$_.Key -eq $Target}) }
foreach ($job in $jobs) {
    $project = Join-Path $projectDir $job.Project
    $log = Join-Path $logDir ($job.Target + '.log')
    $arguments = '-r "' + $project + '" -t "' + $job.Target + '" -j0 -o "' + $log + '"'
    Write-Host ('Building ' + $job.Target)
    $process = Start-Process -FilePath $keil.UV4 -ArgumentList $arguments `
        -WorkingDirectory $projectDir -WindowStyle Hidden -Wait -PassThru
    if (-not (Test-Path -LiteralPath $log -PathType Leaf)) { throw "Missing build log: $log" }
    $text = Get-Content -LiteralPath $log -Raw
    Write-Host $text
    if ($process.ExitCode -gt 1 -or $text -notmatch '0 Error\(s\)') { throw "Build failed: $($job.Target)" }
    $output = Join-Path $projectDir ('Objects/' + $job.Stem + '/STM32ATE_' + $job.Stem)
    & (Join-Path $PSScriptRoot 'export-bin.ps1') -InputFile ($output + '.axf') -OutputFile ($output + '.bin') -KeilRoot $keil.Root
}
Write-Host 'Build and BIN export completed. No hardware download was performed.'
