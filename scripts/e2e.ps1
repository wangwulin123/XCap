#Requires -Version 5
<#
  Run XCap end-to-end scenarios.
  - Runs the xcap_e2e driver (real process, real windows, real IPC)
  - Cleans up stray XCap/xcap_e2e processes before and after
#>
[CmdletBinding()]
param(
  [string]$Scenario = 'all',

  [ValidateSet('Debug', 'Release')]
  [string]$Config = 'Debug',

  [string]$BuildDir = '',

  [string]$ExePath = '',

  [switch]$NoBuild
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
    Write-Host "[e2e] build FAILED (exit=$LASTEXITCODE)"
    exit $LASTEXITCODE
  }
}

$driver = Join-Path $BuildDir "bin\xcap_e2e.exe"
if (-not (Test-Path $driver)) {
  Write-Host "[e2e] driver not found: $driver"
  exit 2
}

if ([string]::IsNullOrWhiteSpace($ExePath)) {
  $ExePath = Join-Path $BuildDir "bin\XCap.exe"
}

# 清理可能残留的进程，避免单实例互斥体把下一轮挡掉
Get-Process -Name 'XCap' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 200

Write-Host "[e2e] scenario=$Scenario exe=$ExePath"
& $driver "--scenario=$Scenario" "--exe=$ExePath"
$code = $LASTEXITCODE

Get-Process -Name 'XCap' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Write-Host "[e2e] exit=$code"
exit $code
