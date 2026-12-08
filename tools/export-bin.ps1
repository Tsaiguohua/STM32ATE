param(
    [Parameter(Mandatory=$true)][string]$InputFile,
    [Parameter(Mandatory=$true)][string]$OutputFile,
    [string]$KeilRoot
)
$OutputEncoding = [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'keil-tools.ps1')
$keilTools = Find-KeilTools -KeilRoot $KeilRoot
if (-not (Test-Path -LiteralPath $InputFile -PathType Leaf)) {
    throw "AXF not found: $InputFile"
}
& $keilTools.FromElf --bin --output $OutputFile $InputFile
if ($LASTEXITCODE -ne 0) { throw "fromelf failed: $LASTEXITCODE" }
Write-Host "BIN exported: $OutputFile"
