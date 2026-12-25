param(
    [string]$ZipPath = "out\Release\MawGram-portable-x64.zip",
    [string]$OutSetup = "out\Release\MawGram-setup-x64.exe"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$rootDir = Split-Path -Parent $scriptDir
$buildDir = Join-Path $scriptDir "build"

cmake -S $scriptDir -B $buildDir -G "Visual Studio 17 2022" -A x64
cmake --build $buildDir --config Release

$stubExe = Join-Path $buildDir "Release\MawGram-setup-x64.exe"
if (-not (Test-Path $stubExe)) {
    throw "Built installer not found: $stubExe"
}

$fullZip = Join-Path $rootDir $ZipPath
$fullOut = Join-Path $rootDir $OutSetup

if (-not (Test-Path $fullZip)) {
    Write-Host "ZIP payload not found at $fullZip - copying standalone setup stub to $fullOut"
    Copy-Item $stubExe $fullOut -Force
    exit 0
}

Write-Host "Packing $fullZip into $fullOut ..."
$stubBytes = [System.IO.File]::ReadAllBytes($stubExe)
$zipBytes  = [System.IO.File]::ReadAllBytes($fullZip)

$fs = [System.IO.File]::Open($fullOut, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
try {
    $bw = New-Object System.IO.BinaryWriter($fs)
    $bw.Write($stubBytes)
    $bw.Write($zipBytes)
    $bw.Write([System.Text.Encoding]::ASCII.GetBytes("MAWZIP01"))
    $bw.Write([UInt64]$stubBytes.LongLength)
    $bw.Write([UInt64]$zipBytes.LongLength)
    $bw.Flush()
} finally {
    $fs.Close()
}
Write-Host "Done! Ready: $fullOut ($([math]::Round((Get-Item $fullOut).Length / 1MB, 2)) MB)"
