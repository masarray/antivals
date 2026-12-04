param([string]$Root = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
$rootPath = (Resolve-Path -LiteralPath $Root).Path
$manifest = Join-Path $rootPath 'sha256.txt'
if ((Get-Content (Join-Path $rootPath 'revision.txt') -Raw).Trim() -ne 'ddbeb526ed57e7ac82a76e110d332fdd53b691b8') { throw 'Unexpected AntiVals revision' }
$seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($line in Get-Content -LiteralPath $manifest) {
    if ($line -notmatch '^([a-fA-F0-9]{64})  (.+)$') { throw 'Malformed manifest' }
    $hash = $Matches[1]; $rel = $Matches[2]
    $path = [IO.Path]::GetFullPath([IO.Path]::Combine($rootPath,$rel))
    if (!$path.StartsWith($rootPath + [IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) { throw 'Path escape' }
    if (!$seen.Add($path)) { throw 'Duplicate manifest entry' }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $hash) { throw "Hash mismatch: $rel" }
}
if ($seen.Count -lt 30) { throw 'Incomplete manifest' }
$bundle = Join-Path $rootPath 'AntiVals-Audition.vst3'
if (!(Test-Path -LiteralPath $bundle -PathType Container)) { throw 'Missing VST3 directory' }
foreach ($file in Get-ChildItem -LiteralPath $bundle -File -Recurse) {
    if (!$seen.Contains($file.FullName)) { throw "Unmanifested bundle file: $($file.Name)" }
}
Write-Host "PASS: exact revision, $($seen.Count) manifest files, complete VST3 bundle. No files installed."
