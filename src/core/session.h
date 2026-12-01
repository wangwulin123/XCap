// 会话契约：状态机、显示器信息、单次截图会话的载���（实施计划 §4.1）
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <memory>
#include <vector>

#include "geometry.h"

namespace xcap {

enum class SessionState {
  Idle = 0,      // 待机（无遮罩）
  Overlay,       // 遮罩已显示，等待选择
  HoverSelect,   // 悬停高亮某个窗口/桌面
  Selecting,     // 正在拖拽框选
  Decision,      // 选区已确定，决策条可见
  ScrollSelect,  // 长截图模式下选择采集区
  CapLong,       // 长截图采集中（等待滚动）
  Scrolling,     // 正在拼接新帧
};

const char* SessionStateName(SessionState state);

struct MonitorInfo {
  Rect physicalBounds;  // 物理像素虚拟桌面坐标
  Rect physicalWork;    // 物理像素工作区（已扣任务栏）
  float scale = 1.0f;   // DPI / 96
  int id = 0;           // 系统显示���句柄值（仅作标识）
  bool primary = false;
};

// 长截图会话：拼接缓存载体（T2.5 使用）
struct ScrollSession {
  Rect selection;        // 采集区（物理像素）
  int frameCount = 0;    // 已拼接帧数
  int totalHeight = 0;   // 累计高度（物理像素）
  bool reachedEnd = false;
  std::vector<uint8_t> preview;  // 预览缩略图（BGRA）
  // 「是否在长截图 / 是否暂停 / 是否保留待续拼」也归会话层（技术方案 §10.2 唯一事实源），
  // UI 不再自己留一份标记，避免两边判断错开出现两套 UI
  bool active = false;
  bool paused = false;
  bool cached = false;
  bool bannerIntroShown = false;  // 本次会话是否已经出现过引导横幅
};

struct Session {
  SessionState state = SessionState::Idle;
  Rect selectionPhysical;     // 选区（物理像素虚拟桌面坐标）
  int anchorMonitorId = -1;   // 交集面积最大的屏（并列取起始屏）
  bool guideShownOnce = false;
  std::unique_ptr<ScrollSession> scroll;
};

}  // namespace xcap
