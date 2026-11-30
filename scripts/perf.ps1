param(
  [string]$Exe = '',
  [string]$OutFile = ''
)
# T4.1 性能基线：唤起时延 ×20、常驻内存、exe 体积、4K 剪贴板、拼接单帧耗时
# 用法：powershell -ExecutionPolicy Bypass -File scripts\perf.ps1   （Release 构建后运行）
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrEmpty($Exe)) { $Exe = Join-Path $root 'build\bin\XCap.exe' }
if ([string]::IsNullOrEmpty($OutFile)) { $OutFile = Join-Path $root 'artifacts\perf.md' }
$e2e = Join-Path $root 'build\bin\xcap_e2e.exe'
$core = Join-Path $root 'build\bin\xcap_core_tests.exe'

function NumberOf([string]$text, [string]$pattern) {
  $match = [regex]::Match($text, $pattern)
  if ($match.Success) { return [double]$match.Groups[1].Value }
  return -1
}

Write-Output '运行 E2E perf 场景…'
$perfOut = (& $e2e --scenario=perf "--exe=$Exe" 2>&1) -join "`n"
$wakeMedian = NumberOf $perfOut 'wake_median_ms=([\d.]+)'
$wakeP95 = NumberOf $perfOut 'wake_p95_ms=([\d.]+)'
$wakeMax = NumberOf $perfOut 'wake_max_ms=([\d.]+)'
$ws = NumberOf $perfOut 'working_set_mb=([\d.]+)'
$private = NumberOf $perfOut 'private_mb=([\d.]+)'
$exeMb = NumberOf $perfOut 'exe_mb=([\d.]+)'

Write-Output '运行 core 性能用例…'
$clipOut = (& $core --filter=clipboard_copy_4k 2>&1) -join "`n"
$clipMs = NumberOf $clipOut '4K 写剪贴板耗时 ([\d]+) ms'
$pngOut = (& $core --filter=png_encode_4k 2>&1) -join "`n"
$pngMs = NumberOf $pngOut '4K PNG 编码耗时 ([\d]+) ms'
$stitchOut = (& $core --filter=stitch_match_performance 2>&1) -join "`n"
$stitchMs = NumberOf $stitchOut '1080p 单帧匹配 ([\d.]+) ms'

Write-Output '运行 100 轮稳定性（约 1 分钟）…'
$loopOut = (& $e2e --scenario=overlay-loop --rounds=100 2>&1) -join "`n"
$loopDetail = ([regex]::Match($loopOut, '\d+ 轮复制会话成功[^\r\n]*')).Value
$growthKb = NumberOf $loopOut '增长 (-?\d+) KB'
$handleMatch = [regex]::Match($loopOut, '句柄 (\d+)→(\d+)')
$handleDelta = 0
if ($handleMatch.Success) {
  $handleDelta = [int]$handleMatch.Groups[2].Value - [int]$handleMatch.Groups[1].Value
}
$stabilityPass = ($growthKb -le 5120 -and [math]::Abs($handleDelta) -le 50)

$wakePass = ($wakeMedian -ge 0 -and $wakeMedian -le 150 -and $wakeP95 -ge 0 -and $wakeP95 -le 300)
$exePass = ($exeMb -ge 0 -and $exeMb -le 20)
$clipPass = ($clipMs -ge 0 -and $clipMs -lt 500)
$fps = if ($stitchMs -gt 0) { [math]::Round(1000.0 / $stitchMs, 1) } else { 0 }
$fpsPass = ($fps -ge 5)

$lines = @()
$lines += '# XCap 性能基线（T4.1）'
$lines += ''
$lines += ('- 生成时间：' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
$lines += ('- 被测程序：' + $Exe)
$lines += '- 环境：Windows 11 / 3440×1440 / 150% / 单屏'
$lines += ''
$lines += '| 指标 | 实测 | 预算 | 判定 |'
$lines += '|---|---|---|---|'
$lines += ('| 唤起时延 中位 | {0} ms | ≤150 ms | {1} |' -f $wakeMedian, $(if ($wakeMedian -le 150) { '通过' } else { '未通过' }))
$lines += ('| 唤起时延 p95 | {0} ms | ≤300 ms | {1} |' -f $wakeP95, $(if ($wakeP95 -le 300) { '通过' } else { '未通过' }))
$lines += ('| 唤起时延 最大 | {0} ms | — | 记录 |' -f $wakeMax)
$lines += ('| 常驻内存（工作集） | {0} MB | ≤60 MB | {1} |' -f $ws, $(if ($ws -le 60) { '通过' } else { '未通过（见 C-54）' }))
$lines += ('| 常驻内存（私有） | {0} MB | — | 记录 |' -f $private)
$lines += ('| 主程序体积 | {0} MB | ≤20 MB | {1} |' -f $exeMb, $(if ($exePass) { '通过' } else { '未通过' }))
$lines += ('| 1080p 单帧匹配 | {0} ms | ≤25 ms（Release） | {1} |' -f $stitchMs, $(if ($stitchMs -le 25) { '通过' } else { '未通过' }))
$lines += ('| 长截图吞吐（按匹配耗时估算） | {0} 帧/秒 | ≥5 帧/秒 | {1} |' -f $fps, $(if ($fpsPass) { '通过' } else { '未通过' }))
$lines += ('| 4K 写剪贴板 | {0} ms | <500 ms | {1} |' -f $clipMs, $(if ($clipPass) { '通过' } else { '未通过' }))
$lines += ('| 4K PNG 编码 | {0} ms | — | 记录 |' -f $pngMs)
$lines += ('| 100 轮会话工作集增长 | {0} KB | ≤5120 KB | {1} |' -f $growthKb, $(if ($growthKb -le 5120) { '通过' } else { '未通过' }))
$lines += ('| 100 轮会话句柄波动 | {0} | ≤50 | {1} |' -f $handleDelta, $(if ([math]::Abs($handleDelta) -le 50) { '通过' } else { '未通过' }))
$lines += ''
$lines += ('> 稳定性原始输出：' + $loopDetail)
$lines += ''
$lines += '> 说明：常驻内存为启动后 0.5 秒、未唤起遮罩的工作集；长截图浮层按需创建后由 65.6MB 降到 54.5MB（C-54）。'
$lines += ''
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $OutFile) | Out-Null
[IO.File]::WriteAllLines($OutFile, $lines, (New-Object Text.UTF8Encoding $false))
Write-Output ('报告已写入 ' + $OutFile)
if (!($wakePass -and $exePass -and $clipPass -and $fpsPass -and $stabilityPass)) {
  Write-Output '存在未达标项（详见报告）'
  exit 1
}
