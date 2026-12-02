// 长截图拼接第一步（实施计划 T2.3a-c / T2.9b）：灰度化、降采样、行采样粗筛与 NCC 精配。
// 输入是物理像素 BGRA 帧，输出是「新帧相对上一帧的垂直位移 s」：
//   s > 0：内容整体上移（用户向下滚动），新内容出现在底部；
//   s < 0：内容整体下移（用户向上滚动），新内容出现在顶部。
// 选区里不可滚动的固定上下区域（页头/页脚/工具栏）不参与位移投票，单独报告为 topBand/bottomBand。
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <cstdint>
#include <vector>

#include "PixelComposer.h"

namespace xcap {

struct GrayImage {
  int width = 0;
  int height = 0;
  int scale = 1;  // 1＝原分辨率，2＝1/2 降采样
  std::vector<uint8_t> pixels;

  uint8_t At(int x, int y) const {
    return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
  }
};

// BGRA（内存序 B,G,R,A）→ 标准亮度 0.299R + 0.587G + 0.114B
uint8_t LumaOf(uint32_t bgra);
// scale=1 逐像素；scale=2 取 2×2 块均值（金字塔第一层，抗噪且提速）
GrayImage ToGray(const Bitmap& bitmap, int scale = 1);

struct MatchConfig {
  int coarseStep = 4;        // 粗筛位移步长（原分辨率像素）
  int coarseRowStep = 8;     // 粗筛行采样步长
  int coarseColumnStep = 8;  // 粗筛列采样步长
  int fineRadius = 4;        // 精配在粗筛最优值附近 ±4px 搜索（1px 步长）
  int fineRowStep = 2;
  int fineColumnStep = 4;
  double threshold = 0.92;   // NCC 接受阈值（技术方案 §7.2）
  // "确信"分数线：低于它、且与次优候选几乎同分（差距 < ambiguousMargin）时，
  // 不再把粗筛结果当定论，回原分辨率密扫重算一遍（C-80）。
  // 真正对齐的两帧 NCC 通常 ≥0.98；0.92~0.97 又互相咬得很紧的，往往是重复内容/空白区的伪峰
  double confidentScore = 0.98;
  double ambiguousMargin = 0.02;
  // 平均灰度绝对差兜底阈值：纯色页面 NCC 方差太小，逐像素几乎相同也应当接受
  double maxMeanAbsDiff = 6.0;
  // 兜底还必须满足「逐点几乎相同」的比例下限：网格线/滚动条这类高对比离群点会把 NCC
  // 从 0.99 拉到 0.2，但画面其实只有 8% 的采样点不一致；反过来"行均值相同、画面完全不同"
  // 的一致率接近 0，靠这条挡在门外（技术方案 §7.2 判定）
  double minAgreeRatio = 0.9;
  // 检测不到固定顶带时，匹配仍排除的顶部行数（粘性页头兜底；C-70 起以检测结果为准）
  int stickyHeaderPx = 64;
  int maxSearchPermille = 900;  // 搜索范围上限＝上一帧高度的 90%
  int minOverlapRows = 32;      // 重叠区不足 32 行不做匹配（绝对下限）
  // 重叠比例下限（%）：重叠区太小时 NCC 不可信——几十行空白/重复内容就能到 0.95+，
  // 重复内容还会在「多跳一个周期」的位置拿高分，把单帧位移放大成几倍（C-80）。
  // 25% 表示位移最多到内容窗的 75%，超出部分宁可跳过该帧等下一帧
  int minOverlapPercent = 25;
  // 金字塔粗筛：先在 1/2 分辨率上找候选位移，再回原分辨率精配/核验（技术方案 §7.2 步骤 1）
  bool usePyramid = true;
  // ---- 固定上下边带（C-70）----
  // 选区里不可滚动的区域：两帧同位置的整行几乎逐像素相同，靠这个特征识别。
  // 不排除它们的话，固定区域的「完全重合」会把结果拉向 0 位移，页脚一大就判成拼接失败。
  bool detectStaticBands = true;
  // 兜底口径不能绕过「画面确实是同一段内容」的判定，见 maxMeanAbsDiff/minAgreeRatio
  int minStaticBandPx = 12;      // 短于该高度的连续相同行不算固定边带
  int maxStaticBandPercent = 40;  // 单侧边带最多占帧高比例（防止把整幅画面当边带吃掉）
  double staticBandTolerance = 2.0;  // 一行内灰度平均绝对差 ≤ 该值视为「这一行没动」
  // 方向先验：+1 只先找向前（offset>0）的位移、-1 只先找向后；调用方按滚轮方向设置。
  // 重复内容（等距的行/卡片）会让「往回正好一个周期」也拿到接近满分，先验能把这种别名挡掉（C-77）
  int preferredSign = 0;
  // 固定边带高度由调用方指定（≥0 时不再自行检测）：吸顶栏可能这一帧显示、下一帧隐藏，
  // 两帧的内容窗起点不同，必须分别告诉匹配器，否则位移会被边带高度带偏（C-78）
  int forcedTopRows = -1;
  int forcedBottomRows = -1;
  int forcedPrevTopRows = -1;   // <0 表示与 forcedTopRows 相同
  int forcedPrevBottomRows = -1;
};

struct MatchOutcome {
  bool matched = false;
  int offset = 0;      // 有符号垂直位移（原分辨率像素）；0＝整帧重合
  double score = 0.0;  // 最佳 NCC
  // 最佳候选的逐点一致率（0~1）：NCC 被少量高对比离群点拉低时靠它兜底，诊断"为什么判错"时用
  double agreeRatio = 0.0;
  // 对齐区域的平均灰度绝对差：大面积纯色（网页色块/空白）时 NCC 方差太小，
  // 用「几乎逐像素相同」来兜底，避免把纯色页面误判成拼接失败
  double meanAbsDiff = 255.0;
  int topBand = 0;     // 检测到的固定顶带行数（不参与位移投票、也不重复拼进长图）
  int bottomBand = 0;  // 检测到的固定底带行数
};

// 两帧同宽时求垂直位移；不可匹配（宽度不同/重叠不足/相关度低）返回 matched=false
MatchOutcome MatchVerticalShift(const Bitmap& prev, const Bitmap& next,
                                const MatchConfig& config = {});

// 归一化互相关：比较 a 与 b 各取 (w × rows) 的区域，按 rowStep/colStep 采样
double NccScore(const GrayImage& a, int ax0, int ay0, const GrayImage& b, int bx0, int by0,
                int w, int rows, int rowStep, int colStep);

}  // namespace xcap
