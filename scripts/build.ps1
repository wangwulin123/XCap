#Requires -Version 5
<#
  Build XCap.
  Works from any working directory and inside a git worktree (repo root is resolved via git).
#>
[CmdletBinding()]
param(
  [ValidateSet('Debug', 'Release')]
  [string]$Config = 'Debug',

  [string]$BuildDir = '',

  [string]$Generator = 'Visual Studio 18 2026',

  [ValidateSet('x64', 'Win32')]
  [string]$Arch = 'x64',

  [switch]$Reconfigure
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

$stopwatch = [System.Diagnostics.Stopwatch]::StartNew()

$cacheFile = Join-Path $BuildDir 'CMakeCache.txt'
if ($Reconfigure -or -not (Test-Path $cacheFile)) {
  Write-Host "[build] configuring $BuildDir"
  & cmake -S $repoRoot -B $BuildDir -G $Generator -A $Arch
  if ($LASTEXITCODE -ne 0) {
    $stopwatch.Stop()
    Write-Host "[build] configure FAILED (exit=$LASTEXITCODE, $([int]$stopwatch.Elapsed.TotalMilliseconds)ms)"
    exit $LASTEXITCODE
  }
}

Write-Host "[build] building config=$Config"
& cmake --build $BuildDir --config $Config -- /m
$code = $LASTEXITCODE
$stopwatch.Stop()

$exe = Join-Path $BuildDir "bin\XCap.exe"
$tests = Join-Path $BuildDir "bin\xcap_core_tests.exe"
Write-Host "[build] exit=$code elapsed=$([int]$stopwatch.Elapsed.TotalSeconds)s"
if (Test-Path $exe) { Write-Host "[build] artifact: $exe" }
if (Test-Path $tests) { Write-Host "[build] artifact: $tests" }
exit $code
