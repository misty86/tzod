# update.ps1 - installs a newer release of the game into this folder. The game starts it when the
# player presses "Update" (src/tank/Updater.cpp): it waits for the game to quit, downloads the
# release package, copies it over the game folder and starts the game again.
# config.cfg, saved games and own maps stay: the package does not contain them.
param(
  [Parameter(Mandatory = $true)][int]$GamePid,
  [Parameter(Mandatory = $true)][string]$Url,
  [Parameter(Mandatory = $true)][string]$Dir
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue' # the progress bar makes downloads very slow in PowerShell 5
$Host.UI.RawUI.WindowTitle = 'Tank: Zone of Death - update'
$tmp = Join-Path $env:TEMP ('tzod-update-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
try {
  Write-Host 'Waiting for the game to quit...'
  Wait-Process -Id $GamePid -Timeout 30 -ErrorAction SilentlyContinue
  New-Item -ItemType Directory $tmp | Out-Null

  Write-Host "Downloading $Url"
  [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
  Invoke-WebRequest -Uri $Url -OutFile "$tmp\package.zip" -UseBasicParsing

  Write-Host 'Unpacking...'
  Expand-Archive "$tmp\package.zip" "$tmp\files"
  $src = "$tmp\files"
  $top = @(Get-ChildItem $src)
  if ($top.Count -eq 1 -and $top[0].PSIsContainer) { $src = $top[0].FullName } # tzod-net-<version>\
  if (-not (Test-Path "$src\tank.exe")) { throw 'there is no tank.exe in the package' }

  Write-Host "Installing into $Dir"
  robocopy $src $Dir /E /R:5 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
  if ($LASTEXITCODE -ge 8) { throw "could not copy the files (robocopy exit code $LASTEXITCODE)" }

  Write-Host 'Done, starting the game'
  Start-Process -FilePath "$Dir\tank.exe" -WorkingDirectory $Dir
}
catch {
  Write-Host "Update failed: $_" -ForegroundColor Red
  Write-Host 'Download the release by hand: https://github.com/misty86/tzod/releases/latest'
  Read-Host 'Press Enter to close'
  exit 1
}
finally {
  Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
