// 长截图拼接引擎（实施计划 T2.3d / T2.9c）：首帧全量 + 后续帧只补新增行；
// 整帧重合计一次无变化，3 次提示到末尾；匹配失败中断但保留已拼部分。
// 选区里不可滚动的上下固定区域单独存一份（topBand/bottomBand），长图输出＝
// 首帧顶带 + 拼接出来的滚动内容 + 首帧底带，上下区域始终原样；
// 位移有符号：向下滚动追加到底部，向上滚动插入到顶部（C-70）。
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <filesystem>
#include <memory>
#include <vector>

#include "FrameBuffer.h"
#include "NccMatcher.h"
#include "PixelComposer.h"

namespace xcap {

struct StitchConfig {
  MatchConfig match;
  int noChangeLimit = 3;  // 连续无变化达到该值判定「已到内容末尾」
};

enum class StitchStatus {
  Appended = 0,  // 追加/插入新内容
  NoChange,      // 整帧重合（可能到末尾）
  Broken,        // 匹配失败：中断，已拼部分保留
};

class StitchEngine {
 public:
  // tempDir 为空表示只允许内存缓冲（超过 15000 行会失败）
  explicit StitchEngine(std::filesystem::path tempDir = {}, StitchConfig config = {});

  // 首帧整帧追加；失败（空帧/内存超限）返回 false
  bool Start(const Bitmap& firstFrame);
  // 追加下一帧：返回追加/无变化/中断。
  // countNoChange=false 用于"补抓"的一帧（滚轮已停、只是再确认一次）：它照常参与拼接，
  // 但整帧无变化时不计入「已到内容末尾」的连续计数，否则每次停手都会误报末尾
  StitchStatus AddFrame(const Bitmap& nextFrame, bool countNoChange = true);

  // 方向先验（+1 只先找向前、-1 只先找向后）：调用方按最近的滚轮方向设置，
  // 避免重复内容把位移匹配到反方向、让预览视口往回跳（C-77）
  void SetPreferredDirection(int sign) { config_.match.preferredSign = sign; }

  // 最终长图高度＝顶带 + 已拼内容 + 底带（没识别出边带时等于已拼内容高）
  int totalHeight() const;
  int width() const { return width_; }
  int topBandHeight() const { return topBandHeight_; }
  int bottomBandHeight() const { return bottomBandHeight_; }
  int contentHeight() const { return buffer_ != nullptr ? buffer_->totalHeight() : 0; }
  int frameCount() const { return frameCount_; }
  int noChangeCount() const { return noChangeCount_; }
  int lastOffset() const { return lastOffset_; }  // 最近一帧求出的有符号位移（诊断/测试通道用）
  double lastScore() const { return lastScore_; }
  double lastAgreeRatio() const { return lastAgreeRatio_; }
  // 最近一帧实际插入/追加的行数（诊断用：向上滚动 插入行 应等于 |位移|，
  // 差得离谱就说明位移被重复内容带偏，长图会出现重复段或空档）
  int lastPrependRows() const { return lastPrependRows_; }
  int lastAppendRows() const { return lastAppendRows_; }
  // 最近一帧内容窗顶部相对缓冲起点的文档行号（>0 表示还在下方，<0 表示已滚到起点之上）
  int lastFrameTop() const { return lastFrameTop_; }
  // 缓冲第 0 行对应文档的哪一行（相对首帧内容窗顶部）：向上滚动插入行时它会变小，
  // 缩略图据此判断「整张预览是否要重画」（内容整体下移，不能再按增量往下接）
  int contentOrigin() const { return contentTop_; }
  // 当前视口（可滚动内容窗）在最终长图里的起始行与高度：预览用它画「视口矩形」，
  // 用户滚到哪、矩形就跟到哪（C-74）
  int viewportTop() const;
  int viewportHeight() const;
  bool broken() const { return broken_; }
  bool bandsLocked() const { return bandsLocked_; }

  // 按最终长图的行序读回（顶带 → 内容 → 底带）：缩略图与流式保存走它
  bool ReadRows(int y0, int rows, std::vector<uint32_t>* out) const;
  // 最终长图整图（测试与内存内小图用）
  std::vector<uint32_t> Materialize() const;

  // 滚动内容缓冲（不含上下固定带）；旧调用方与测试读它
  FrameBuffer* buffer() { return buffer_.get(); }
  const Bitmap& previous() const { return previous_; }
  const StitchConfig& config() const { return config_; }
  // 这一帧顶部/底部是否还是那块固定区域（吸顶栏可能滚动时隐藏、回滚时又出现）
  bool TopBandVisibleIn(const Bitmap& frame) const;
  bool BottomBandVisibleIn(const Bitmap& frame) const;

  void Reset();

 private:
  // 把裁剪出来的一段行拷成位图
  static Bitmap CropRows(const Bitmap& source, int y0, int rows);
  // 首次测出固定边带：把首帧拆成「顶带 / 内容 / 底带」，内容进缓冲
  bool LockBands(int top, int bottom);

  std::filesystem::path tempDir_;
  StitchConfig config_;
  std::unique_ptr<FrameBuffer> buffer_;
  Bitmap previous_;
  // 边带锁定前的首帧（锁定后释放）：未滚动时输出就是它
  Bitmap firstFrame_;
  Bitmap topBand_;
  Bitmap bottomBand_;
  int width_ = 0;
  int frameHeight_ = 0;
  int topBandHeight_ = 0;
  int bottomBandHeight_ = 0;
  // 文档行号：缓冲第 0 行、上一帧内容窗第 0 行分别是文档的哪一行（相对首帧内容窗顶部）
  int contentTop_ = 0;
  int previousFrameTop_ = 0;
  int frameCount_ = 0;
  int noChangeCount_ = 0;
  int lastOffset_ = 0;
  int lastPrependRows_ = 0;
  int lastAppendRows_ = 0;
  int lastFrameTop_ = 0;
  double lastScore_ = 0.0;
  double lastAgreeRatio_ = 0.0;
  bool broken_ = false;
  bool bandsLocked_ = false;
  // 连续多少帧因为"方向与滚轮不一致"被跳过（达到上限才判中断）
  int skippedFrames_ = 0;
  // 最近一帧实际的内容窗高度（吸顶栏隐藏时会变高）：预览的视口矩形按它算高度
  int lastContentRows_ = 0;
  // 上一帧里顶部/底部那块固定区域是否真的出现（吸顶栏隐藏时不出现）
  bool prevTopVisible_ = true;
  bool prevBottomVisible_ = true;
};

}  // namespace xcap
