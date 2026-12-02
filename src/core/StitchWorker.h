// 长截图拼接工作线程（实施计划 T2.3 性能修复）：抓好的整帧进队列，
// 匹配/追加/落盘都在这里做，UI 线程只收结果、只刷浮层。
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "FrameBuffer.h"
#include "StitchEngine.h"

namespace xcap {

// 引擎状态快照：UI 线程读它，避免直接碰工作线程正在改的 StitchEngine
struct StitchStats {
  int width = 0;
  int totalHeight = 0;   // 最终长图高度＝顶带 + 拼接内容 + 底带
  int contentHeight = 0; // 其中滚动内容的高度（不含固定边带）
  int topBand = 0;       // 识别出的固定顶带行数（不滚动的区域）
  int bottomBand = 0;    // 识别出的固定底带行数
  int frameCount = 0;
  int noChangeCount = 0;
  int noChangeLimit = 0;
  int lastOffset = 0;  // 最近一帧求出的有符号位移（>0 向下滚动 / <0 向上滚动）
  // 诊断：最近一帧实际追加/插入的行数，以及该帧内容窗顶部在缓冲里的文档行号。
  // 向上滚动时 插入行 应等于 |位移|；对不上就说明位移被重复内容带偏（长图会重复/缺行）
  int lastPrependRows = 0;
  int lastAppendRows = 0;
  int lastFrameTop = 0;
  int contentTop = 0;
  double lastScore = 0.0;       // 最近一帧的 NCC（诊断匹配质量）
  double lastAgreeRatio = 0.0;  // 最近一帧的逐点一致率
  // 当前视口在长图中的起始行与高度（不含固定上下边带）：预览用它画跟随滚动的视口矩形
  int viewportTop = 0;
  int viewportHeight = 0;
  bool broken = false;
};

// 拼接结果的缩略快照：预览图直接画它（真实长图的等比缩小版，不是占位条）
struct StitchPreview {
  int width = 0;
  int height = 0;
  std::vector<uint32_t> pixels;  // 0xAARRGGBB，与 Bitmap 同格式
};

// 单帧处理结果：交给 UI 线程决定提示文案与浮层刷新
struct StitchFrameOutcome {
  StitchStatus status = StitchStatus::Broken;
  StitchStats stats;
  // Broken 时重算的匹配信息，只用于日志定位原因（页面到头 / 参数不适用）
  int debugOffset = 0;
  double debugScore = 0.0;
  double debugMeanAbsDiff = 0.0;
};

class StitchWorker {
 public:
  // 滚动快而拼接慢时只保留最近几帧：过期帧拼进去只会让预览更慢
  static constexpr size_t kMaxQueuedFrames = 3;

  using ResultCallback = std::function<void(const StitchFrameOutcome&)>;

  StitchWorker() = default;
  ~StitchWorker();

  StitchWorker(const StitchWorker&) = delete;
  StitchWorker& operator=(const StitchWorker&) = delete;

  // 新建会话：首帧整帧入缓冲，随后启动工作线程
  bool Start(std::filesystem::path tempDir, StitchConfig config, const Bitmap& firstFrame);
  // 复用已有会话（切回普通截图后保留的拼接数据），只重启线程
  bool Resume();
  // 停线程并丢弃待处理帧，会话数据保留（可续拼、可保存）
  void Pause();
  // 停线程并释放会话数据（临时目录由调用方删除）
  void Reset();

  bool hasSession() const;
  bool running() const;

  // 入队即返回；线程未运行时返回 false。
  // countNoChange=false：补抓帧（滚轮已停，只是再确认一次），无变化时不计入「到末尾」计数
  bool EnqueueFrame(Bitmap frame, bool countNoChange = true);
  // 方向先验：+1＝只先找向前位移（滚轮向下）、-1＝只先找向后位移（滚轮向上）
  void SetPreferredDirection(int sign);
  // 在 worker 线程回调；UI 线程要自己切回去再碰窗口
  void SetResultCallback(ResultCallback callback);

  StitchStats stats() const;
  int droppedFrames() const;
  // 取最新缩略图（UI 线程复制一份，避免和拼接线程抢 FrameBuffer）
  bool FetchPreview(StitchPreview* out) const;

  // 等队列清空 + 在途帧完成，再取出整图（复制/保存用）
  bool Materialize(std::vector<uint32_t>* pixels, int* width, int* height);
  // 等空闲后按行读缓冲：超长图流式保存用，整幅图不进内存
  bool ReadRows(int y0, int rows, std::vector<uint32_t>* out);
  // 等队列清空 + 在途帧完成（测试通道要确定性节奏）
  void WaitIdle();

 private:
  // 待拼接的一帧：位图 + 这一帧是否参与「到末尾」的无变化计数
  struct QueuedFrame {
    Bitmap frame;
    bool countNoChange = true;
  };

  void Run();
  StitchFrameOutcome ProcessFrame(const Bitmap& frame, bool countNoChange);
  StitchStats StatsLocked() const;
  // 把新增的行按等比降到缩略图（每帧只处理新行长；整图比例对所有行一致）。
  // restart=true 时整张重画：向上滚动把头插进来会让已有内容整体下移，增量接不上去
  void UpdatePreviewLocked(bool restart = false);

  mutable std::mutex mutex_;
  // 发布快照专用锁：UI 线程每帧都要读统计/预览，不能让它去等拼接线程手里那把引擎锁
  //（AddFrame 单帧就要 10~25ms，等锁等于整帧卡住 UI）。锁顺序固定为 mutex_ → publishMutex_
  mutable std::mutex publishMutex_;
  std::condition_variable frameCv_;  // worker 等新帧
  std::condition_variable idleCv_;   // WaitIdle/Materialize 等空闲
  std::deque<QueuedFrame> queue_;
  std::unique_ptr<StitchEngine> engine_;
  std::filesystem::path tempDir_;
  StitchConfig config_;
  std::thread thread_;
  bool running_ = false;
  bool busy_ = false;
  int dropped_ = 0;
  // 上一帧时内容缓冲的文档原点：变小说明发生了「向上滚动」，缩略图必须整张重画
  int lastContentOrigin_ = 0;
  // 缩略图可信范围：源像素行 [0, previewValidRows_) 与当前长图一致；
  // 生成时的总高也要记下来——固定底带整段下移，从「上次总高 − 底带高」之后的行都过期了
  int previewValidRows_ = 0;
  int previewGeneratedTotal_ = 0;
  StitchPreview preview_;
  StitchStats publishedStats_;
  ResultCallback callback_;
};

}  // namespace xcap
