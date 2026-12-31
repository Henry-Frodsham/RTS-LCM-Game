# Copyright (c) 2026 Henry Frodsham
#
# the local pipeline: everything a branch must pass before it is merged
# (AGENTS.md), run on this machine and never in the cloud. stages stop at
# the first failure. from anywhere:
#
#   powershell -File product\tools\pipeline.ps1             lint, Windows, Linux
#   powershell -File product\tools\pipeline.ps1 -Tsan       + ThreadSanitizer
#   powershell -File product\tools\pipeline.ps1 -Valgrind   + memcheck (~10 min)
#   powershell -File product\tools\pipeline.ps1 -Full       all of it, and Release
#
# the Linux stages run in WSL (docs/LinuxBuild.md sets it up). the tests
# carry golden hashes of a simulation run (DeterminismTests.cpp), so both
# platforms passing means they compute the same game, bit for bit
param(
  [switch]$Tsan,
  [switch]$Valgrind,
  [switch]$Release,
  [switch]$Full,
  [switch]$SkipLinux
)
# stages are judged by exit codes. 'Stop' would turn a tool's stderr into a
# terminating error under Windows PowerShell's 2>&1
$ErrorActionPreference = 'Continue'
if ($Full) { $Tsan = $true; $Valgrind = $true; $Release = $true }

$Root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$Results = [System.Collections.Generic.List[object]]::new()

function Invoke-Stage([string]$Name, [scriptblock]$Body) {
  Write-Host "`n=== $Name ===" -ForegroundColor Cyan
  $Clock = [Diagnostics.Stopwatch]::StartNew()
  $global:LASTEXITCODE = 0
  & $Body
  $Passed = $LASTEXITCODE -eq 0
  $Results.Add([pscustomobject]@{
      Stage = $Name; Result = $(if ($Passed) { 'pass' } else { 'FAIL' })
      Seconds = [int]$Clock.Elapsed.TotalSeconds })
  if (-not $Passed) { Show-Summary; exit 1 }
}

function Show-Summary {
  Write-Host ''
  $Results | Format-Table -AutoSize | Out-Host
}

function Get-Sources {
  Push-Location $Root
  $Files = git ls-files --cached --others --exclude-standard -- engine src application tests |
    Where-Object { $_ -match '\.(h|cpp)$' -and (Test-Path $_) }
  Pop-Location
  return $Files
}

function Invoke-Linux([string]$Script, [string[]]$Arguments) {
  $LinuxRoot = (wsl.exe wslpath -a ($Root -replace '\\', '/')) 2>$null
  wsl.exe -e bash "$LinuxRoot/tools/$Script" @Arguments
}

Invoke-Stage 'lint (cpplint, AGENTS.md rule 7)' {
  Push-Location $Root
  $Out = cpplint --quiet (Get-Sources) 2>&1 | Where-Object { $_ -notmatch '^Done processing' }
  Pop-Location
  $Out | Out-Host
  $global:LASTEXITCODE = [int]($Out.Count -gt 0)
}

Invoke-Stage 'determinism guard' {
  # the simulation must give the same bits on every platform for lockstep,
  # and the standard library's transcendental functions don't: engine/core/DetMath.h
  $Pattern = 'std::(sin|cos|tan|asin|acos|atan|atan2|exp|log|pow|hypot|cbrt)\s*\('
  $Folders = 'src\sim', 'src\net', 'engine\src\engine\sim', 'engine\src\engine\net' |
    ForEach-Object { Join-Path $Root $_ }
  $Hits = Get-ChildItem $Folders -Recurse -Include *.h, *.cpp | Select-String -Pattern $Pattern
  $Hits | Out-Host
  $global:LASTEXITCODE = [int]($null -ne $Hits)
}

Invoke-Stage 'engine boundary' {
  # the engine names nothing of the game (its include path already keeps the
  # game's headers out), and the simulation doesn't reach for what draws,
  # listens or connects (AGENTS.md rule 14)
  $Named = Get-ChildItem (Join-Path $Root 'engine\src') -Recurse -Include *.h, *.cpp |
    Select-String -CaseSensitive -Pattern 'City|Village|Settlement|Biome|Deposit|Globe|Caravan'
  $Reached = Get-ChildItem (Join-Path $Root 'src\sim'), (Join-Path $Root 'engine\src\engine\sim') -Recurse -Include *.h, *.cpp |
    Select-String -Pattern '#include "(engine/)?(render|ui|input|net|instance)/'
  $Hits = @($Named) + @($Reached) | Where-Object { $_ }
  $Hits | Out-Host
  $global:LASTEXITCODE = [int]($null -ne $Hits)
}

$MSBuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" `
  -latest -products * -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
$Configurations = @('Debug') + $(if ($Release) { @('Release') } else { @() })
foreach ($Configuration in $Configurations) {
  Invoke-Stage "Windows build ($Configuration)" {
    & $MSBuild (Join-Path $Root 'product.sln') /m /nologo /v:minimal `
      /p:Configuration=$Configuration /p:Platform=x64 | Out-Host
  }
  Invoke-Stage "Windows tests ($Configuration)" {
    Push-Location (Join-Path $Root "x64\$Configuration")
    .\tests.exe --minimal | Out-Host
    Pop-Location
  }
}

if (-not $SkipLinux) {
  Invoke-Stage 'Linux build and tests (linux-debug)' { Invoke-Linux 'linux.sh' @('linux-debug', '--minimal') }
  if ($Tsan) {
    Invoke-Stage 'ThreadSanitizer (linux-tsan)' { Invoke-Linux 'linux.sh' @('linux-tsan', '--minimal') }
  }
  if ($Valgrind) {
    Invoke-Stage 'Valgrind memcheck (AGENTS.md rule 2)' { Invoke-Linux 'valgrind.sh' @('memcheck') }
  }
}

Show-Summary
