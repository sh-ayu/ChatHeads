param(
    [string]$Configuration = "release"
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$binDir   = Join-Path $repoRoot "bin\ChatHeads"
$version  = (Get-Content (Join-Path $repoRoot "manifest.json") -Raw | ConvertFrom-Json).version

$tooth = Get-Content (Join-Path $repoRoot "tooth.json") -Raw | ConvertFrom-Json
if ($tooth.version -ne $version) { throw "Version mismatch: manifest.json ($version) != tooth.json ($($tooth.version))" }
$lipRaw = Get-Content (Join-Path $repoRoot "lip.toml") -Raw
if ($lipRaw -notmatch '(?m)^version\s*=\s*"([^"]+)"' -or $Matches[1] -ne $version) {
    throw "Version mismatch: manifest.json ($version) != lip.toml"
}

$files = @(
    (Join-Path $binDir "ChatHeads.dll"),
    (Join-Path $repoRoot "manifest.json"),
    (Join-Path $repoRoot "config.sample.json"),
    (Join-Path $repoRoot "LICENSE"),
    (Join-Path $repoRoot "README.md"),
    (Join-Path $repoRoot "README_JA.md"),
    (Join-Path $repoRoot "include\ChatHeadsApi.h")
)
foreach ($f in $files) {
    if (!(Test-Path $f)) { throw "Missing required release file: $f (run 'xmake build ChatHeads' first)" }
}

$distDir   = Join-Path $repoRoot "dist"
$stageRoot = Join-Path $distDir "stage"
$stageMod  = Join-Path $stageRoot "ChatHeads"
$zipPath   = Join-Path $distDir "ChatHeads-client-windows-x64.zip"

if (Test-Path $stageRoot) { Remove-Item -Recurse -Force $stageRoot }
if (Test-Path $zipPath)   { Remove-Item -Force $zipPath }
New-Item -ItemType Directory -Force -Path $stageMod | Out-Null
foreach ($f in $files) { Copy-Item $f -Destination $stageMod -Force }

Compress-Archive -Path $stageMod -DestinationPath $zipPath -CompressionLevel Optimal
Remove-Item -Recurse -Force $stageRoot
Write-Output "Packaged release archive: $zipPath"
