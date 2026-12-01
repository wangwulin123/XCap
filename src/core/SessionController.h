// 会话状态机：事件与按键语义（实施计划 §4.2）
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <cstdint>
#include <vector>

#include "session.h"

namespace xcap {

// §4.2 迁移表的事件列
enum class SessionEvent {
  Activate = 0,        // 热键/托盘/菜单唤起
  HoverMove,           // 鼠标移动（触发窗口命中）
  PrimaryDown,         // 左键按下
  PrimaryUpLarge,      // 松开且拖拽 ≥4px
  PrimaryUpTiny,       // 松开但 <4px（误触，静默回退）
  ClickNoDrag,         // 单击未拖动 → 按悬停窗口矩形确定选区
  LongShotRequest,     // 点「长截图」/托盘长截图
  ScrollSelectDone,    // 长截图选择完成
  DecideLongShot,      // 决策条点「长截图」
  WheelScroll,         // 滚轮（去抖抓帧）
  SwitchToNormalShot,  // 长截图中切回普通截图
  ConfirmEnter,        // Enter＝确认
  Cancel,              // Esc / 右键 / 取消
};

const char* SessionEventName(SessionEvent event);

// 键盘语义（T1.10b）：不同状态下同一按键含义不同，未生效的按键必须被门控掉
enum class SessionKey {
  Enter = 0,
  CtrlS,
  Esc,
  RightClick,
};

const char* SessionKeyName(SessionKey key);

struct Transition {
  SessionState from = SessionState::Idle;
  SessionEvent event = SessionEvent::Activate;
  SessionState to = SessionState::Idle;
};

// §4.2 的完整迁移表（表驱动：新增状态分支只改表，不散落 if）
const std::vector<Transition>& DefaultTransitions();

// 纯函数：非法组合返回 from（保持不变）
SessionState NextState(SessionState from, SessionEvent event);

// 纯函数：按键在该状态下是否生效（T1.10b）
bool KeyAllowed(SessionState state, SessionKey key);

// 会话控制器：持有状态 + 会话数据 + 单图位图，负责迁移与资源释放
class SessionController {
 public:
  SessionController();
  explicit SessionController(std::vector<Transition> table);

  SessionState state() const { return session_.state; }
  const Session& session() const { return session_; }
  Session& session() { return session_; }

  // 长截图会话（懒创建）：是否在长截图、是否暂停、是否保留待续拼都从这里读写，
  // UI 不再自己维护一份（技术方案 §10.2 唯一事实源）
  ScrollSession& scrollState() {
    if (!session_.scroll) {
      session_.scroll = std::make_unique<ScrollSession>();
    }
    return *session_.scroll;
  }
  const ScrollSession* scrollStateOrNull() const { return session_.scroll.get(); }

  // 合法事件返回 true 并完成迁移；非法事件返回 false，状态与数据都不动
  bool Dispatch(SessionEvent event);
  // 按键入口：门控通过才转为事件（Enter→ConfirmEnter、Esc/右键→Cancel）
  bool DispatchKey(SessionKey key);

  // 合成后的单图（BGRA 像素，宽度 × 高度）；T1.10c 的释放对象
  void SetSingleShot(int width, int height, std::vector<uint32_t> pixels);
  bool HasSingleShot() const { return singleShotWidth_ > 0 && singleShotHeight_ > 0; }
  const std::vector<uint32_t>& singleShot() const { return singleShot_; }
  int singleShotWidth() const { return singleShotWidth_; }
  int singleShotHeight() const { return singleShotHeight_; }

  // 会话结束：回待机并释放位图 / 长截图缓存 / 重置字段（T1.10c）
  void EndSession();

 private:
  const Transition* Find(SessionState from, SessionEvent event) const;

  std::vector<Transition> table_;
  Session session_;
  std::vector<uint32_t> singleShot_;
  int singleShotWidth_ = 0;
  int singleShotHeight_ = 0;
};

}  // namespace xcap
