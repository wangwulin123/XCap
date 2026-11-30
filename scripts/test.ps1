#Requires -Version 5
<#
  Build (optional) and run the unit test suite through ctest.
  Exit code is non-zero when any test fails, so it can gate commits / merges.
#>
[CmdletBinding()]
param(
  [ValidateSet('Debug', 'Release')]
  [string]$Config = 'Debug',

  [string]$BuildDir = '',

  [string]$Filter = '',

  [switch]$NoBuild,

  [switch]$ListOnly
)

$ErrorActionPreference = 'Stop'

function Get-RepoRoot {
  $root = & git rev-parse --show-toplevel 2>$null
  if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($root)) {
    return (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
  }
  return $root.Trim()
}

$repoRoot = Get-RepoRoot
if ([string]::IsNullOrWhiteSpace($BuildDir)) {
  $BuildDir = Join-Path $repoRoot 'build'
}

if (-not $NoBuild) {
  & (Join-Path $PSScriptRoot 'build.ps1') -Config $Config -BuildDir $BuildDir
  if ($LASTEXITCODE -ne 0) {
    Write-Host "[test] build FAILED (exit=$LASTEXITCODE)"
    exit $LASTEXITCODE
  }
}

$exe = Join-Path $BuildDir "bin\xcap_core_tests.exe"
if (-not (Test-Path $exe)) {
  Write-Host "[test] test binary not found: $exe"
  exit 2
}

if ($ListOnly) {
  & $exe --list
  exit $LASTEXITCODE
}

$arguments = @()
if (-not [string]::IsNullOrWhiteSpace($Filter)) {
  $arguments += "--filter=$Filter"
}

Write-Host "[test] running $exe $($arguments -join ' ')"
& $exe @arguments
$code = $LASTEXITCODE
Write-Host "[test] exit=$code"
exit $code
