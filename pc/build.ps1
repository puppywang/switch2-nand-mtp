param(
    [string]$OutDir = "$PSScriptRoot\..\dist"
)
$ErrorActionPreference = "Stop"

$csc = "C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if (-not (Test-Path -LiteralPath $csc)) {
    throw "csc.exe not found at $csc"
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir "NandMtpPull.exe"

& $csc -nologo -optimize+ -platform:x64 `
    -out:$exe `
    -r:System.Web.Extensions.dll `
    (Join-Path $PSScriptRoot "WpdInterop.cs") `
    (Join-Path $PSScriptRoot "NandMtpPull.cs")

if ($LASTEXITCODE -ne 0) {
    throw "csc.exe failed with exit code $LASTEXITCODE"
}

Write-Host "[OK] Built $exe"
if (Test-Path -LiteralPath (Join-Path $OutDir "zstd.exe")) {
    & $exe selftest
    if ($LASTEXITCODE -ne 0) {
        throw "selftest failed with exit code $LASTEXITCODE"
    }
} else {
    Write-Host "[INFO] Place zstd.exe next to $exe to run selftest and backup."
}
