# package.ps1 - the player package of a build: a folder and a zip in OutDir,
#   tzod-net-<Version>\tank.exe, data\..., balance.cfg, update.ps1, CHANGELOG.md, Readme.txt...
# The release workflow (.github/workflows/release.yml) runs it; by hand, after game\make\build.cmd:
#   powershell -ExecutionPolicy Bypass -File game\make\package.ps1 [-Version dev] [-Exe game\build\bin\tank.exe] [-OutDir dist]
param(
  [string]$Version = 'dev',
  [string]$Exe = "$PSScriptRoot\..\build\bin\tank.exe",
  [string]$OutDir = "$PSScriptRoot\..\..\dist"
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$game = (Resolve-Path "$PSScriptRoot\..").Path
$root = Split-Path $game
$name = "tzod-net-$Version"
New-Item -ItemType Directory $OutDir -Force | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$dir = Join-Path $OutDir $name
$zip = "$dir.zip"
if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
if (Test-Path $zip) { Remove-Item $zip -Force }

# the game data without what the game does not read: the sources of the sounds (it plays their
# ogg copies), drawings, the original author's backup copy of fonts.tga
$skip = '\.(wav|psd)$|^textures\\gui\\.+ fonts\.tga$'
$data = (Resolve-Path "$game\data").Path
foreach ($f in Get-ChildItem -LiteralPath $data -Recurse -File) {
  $rel = $f.FullName.Substring($data.Length + 1)
  if ($rel -match $skip) { continue }
  $dst = Join-Path "$dir\data" $rel
  New-Item -ItemType Directory (Split-Path $dst) -Force | Out-Null
  Copy-Item -LiteralPath $f.FullName $dst
}
Copy-Item $Exe "$dir\tank.exe"
foreach ($f in 'balance.cfg', 'update.ps1', 'Readme.txt', 'History.txt', 'license.txt', 'README-network-1.51.txt') {
  Copy-Item "$game\$f" $dir
}
Copy-Item "$root\CHANGELOG.md" $dir

# zip entries with forward slashes and UTF-8 names (the maps have Russian names)
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
try {
  foreach ($f in Get-ChildItem -LiteralPath $dir -Recurse -File) {
    $entry = $name + '/' + $f.FullName.Substring($dir.Length + 1).Replace('\', '/')
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $f.FullName, $entry, 'Optimal')
  }
}
finally { $archive.Dispose() }
Write-Host ("{0} ({1:N1} MB)" -f $zip, ((Get-Item $zip).Length / 1MB))
