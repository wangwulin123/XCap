param(
  [string]$Version = '0.1.0',
  [string]$Exe = '',
  [string]$OutDir = ''
)
# T4.6 portable 打包：Release 单文件解压即用，输出 artifacts\XCap-<version>-portable.zip 与 package-report.md
# 用法：powershell -ExecutionPolicy Bypass -File scripts\package.ps1 -Version 0.1.0（先构建 Release）
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrEmpty($Exe)) { $Exe = Join-Path $root 'build\bin\XCap.exe' }
if ([string]::IsNullOrEmpty($OutDir)) { $OutDir = Join-Path $root 'artifacts' }
if (!(Test-Path $Exe)) { throw "未找到 $Exe，请先构建 Release" }

$exeInfo = Get-Item $Exe
$exeMb = [math]::Round($exeInfo.Length / 1MB, 2)
# Debug/Release 共用一个输出目录：切配置后 MSBuild 可能不重链接，导致 exe 是另一种配置的产物
if ($exeMb -gt 3) {
  throw ("$Exe 体积 $exeMb MB，疑似 Debug 产物；请删除 build\bin\XCap.exe 后重新构建 Release")
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$stage = Join-Path $OutDir ("XCap-" + $Version)
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Copy-Item $Exe (Join-Path $stage 'XCap.exe')

$zip = Join-Path $OutDir ("XCap-" + $Version + "-portable.zip")
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
$zipMb = [math]::Round((Get-Item $zip).Length / 1MB, 2)

# 依赖检查：/MT 静态链接时不应出现 VC 运行库；dumpbin 不可用就记为未检查
$deps = @()
$dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
if ($null -ne $dumpbin) {
  $deps = (& $dumpbin.Source /dependents $Exe 2>&1) | Select-String -Pattern '^\s+\S+\.dll$' | ForEach-Object { $_.ToString().Trim() }
} else {
  $vsRoot = 'C:\Program Files\Microsoft Visual Studio'
  $candidate = Get-ChildItem $vsRoot -Recurse -Filter dumpbin.exe -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($null -ne $candidate) {
    $deps = (& $candidate.FullName /dependents $Exe 2>&1) | Select-String -Pattern '^\s+\S+\.dll$' | ForEach-Object { $_.ToString().Trim() }
  }
}
$vcRuntime = $deps | Where-Object { $_ -match 'VCRUNTIME|MSVCP|MSVCR' }
$dependencyChecked = $deps.Count -gt 0
$pass = ($exeMb -le 20)
$vcStatus = if (!$dependencyChecked) { '未检查' } elseif ($vcRuntime.Count -eq 0) { '通过' } else { '未通过' }

# 可选安装包：有 Inno Setup 就顺手编译，没有就记录跳过（T4.6b）
$iscc = Get-Command iscc.exe -ErrorAction SilentlyContinue
$setupLine = '未编译（未安装 Inno Setup 6，跳过）'
if ($null -ne $iscc) {
  & $iscc.Source (Join-Path $root 'installer\xcap.iss') | Out-Null
  if ($LASTEXITCODE -eq 0) { $setupLine = ('已编译 artifacts\XCap-' + $Version + '-setup.exe') }
}

$report = @()
$report += '# XCap 产物体积与依赖报告（T4.6c）'
$report += ''
$report += ('- 生成时间：' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
$report += ('- 版本：' + $Version)
$report += ('- 便携包：' + $zip)
$report += ''
$report += '| 项 | 实测 | 预算/要求 | 判定 |'
$report += '|---|---|---|---|'
$report += ('| 主程序体积 | {0} MB | ≤20 MB | {1} |' -f $exeMb, $(if ($pass) { '通过' } else { '未通过' }))
$report += ('| 便携包体积 | {0} MB | — | 记录 |' -f $zipMb)
$report += ('| VC 运行库依赖 | {0} | 无 | {1} |' -f $(if (!$dependencyChecked) { '未检查' } elseif ($vcRuntime.Count -eq 0) { '无' } else { ($vcRuntime -join ', ') }), $vcStatus)
$report += ('| 安装包 | {0} | 可选 | 记录 |' -f $setupLine)
$report += ''
if ($dependencyChecked) {
  $report += '系统 DLL 依赖：'
  $report += ''
  foreach ($d in $deps) { $report += ('- ' + $d) }
} else {
  $report += '> dumpbin 不可用，依赖清单未采集；请用 VS 开发者命令行重跑本脚本。'
}
$report += ''
[IO.File]::WriteAllLines((Join-Path $OutDir 'package-report.md'), $report, (New-Object Text.UTF8Encoding $false))
Remove-Item -Recurse -Force $stage
Write-Output ('便携包 ' + $zip + '（' + $zipMb + ' MB），exe ' + $exeMb + ' MB')
Write-Output ('报告 ' + (Join-Path $OutDir 'package-report.md'))
if (!$pass) { exit 1 }
