#include "AppController.h"

#include "app/AppMessages.h"

namespace xcap {

AppController::~AppController() { DestroyMessageWindow(); }

bool AppController::RegisterWindowClass() {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &AppController::WindowProcThunk;
  wc.hInstance = instance_;
  wc.lpszClassName = kMessageWindowClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  const ATOM atom = ::RegisterClassExW(&wc);
  // 同一进程内重复注册（测试里多次 Initialize）视为成功
  return atom != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

LRESULT CALLBACK AppController::WindowProcThunk(HWND window, UINT message, WPARAM wParam,
                                                LPARAM lParam) {
  AppController* self = reinterpret_cast<AppController*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<AppController*>(create->lpCreateParams);
    ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    if (self != nullptr) {
      self->messageWindow_ = window;
    }
  }
  if (self != nullptr) {
    return self->HandleMessage(message, wParam, lParam);
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

LRESULT AppController::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
  // 资源管理器重启后需要重新添加托盘图标
  if (message == TrayService::TaskbarCreatedMessage()) {
    tray_.RestoreAfterExplorerRestart();
    return 0;
  }

  switch (message) {
    case WM_HOTKEY:
      hotkey_.HandleMessage(message, wParam);
      return 0;
    case kMsgQuit:
      quitRequested_ = true;
      DestroyMessageWindow();
      EventLoop::PostQuitToCurrentThread(0);
      return 0;
    case WM_CLOSE:
      quitRequested_ = true;
      DestroyMessageWindow();
      EventLoop::PostQuitToCurrentThread(0);
      return 0;
    case WM_DESTROY:
      EventLoop::PostQuitToCurrentThread(0);
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(messageWindow_, message, wParam, lParam);
}

bool AppController::Initialize(HINSTANCE instance, const std::wstring& commandLine) {
  instance_ = instance != nullptr ? instance : ::GetModuleHandleW(nullptr);
  testMode_ = commandLine.find(L"--test-mode") != std::wstring::npos;
  if (!RegisterWindowClass()) {
    return false;
  }
  messageWindow_ = ::CreateWindowExW(0, kMessageWindowClass, kAppWindowTitle, WS_POPUP, 0, 0, 0, 0,
                                     nullptr, nullptr, instance_, this);
  if (messageWindow_ == nullptr) {
    return false;
  }
  tray_.Create(messageWindow_, kTrayIcon, kTrayIconId);

  // 真实遮罩：每屏一个快照窗；热键唤起、Esc 静默退回托盘
  overlayHost_.Initialize(instance_, &captureRouter_);
  overlayHost_.InitializeFloatBar(L"Ctrl Shift A");
  overlayHost_.SetOnDismiss([this]() { /* 占位态：回到待机，T1.10 接入状态机 */ });
  if (hotkey_.Initialize(messageWindow_, 1)) {
    hotkey_.SetOnPressed([this]() {
      if (overlayHost_.IsVisible()) {
        overlayHost_.Hide();
      } else {
        overlayHost_.Show();
      }
    });
    hotkey_.Register(kModControl | kModShift, static_cast<UINT>('A'));
  }

  // 测试模式才开启控制通道：正常使用时不监听任何 IPC
  if (testMode_) {
    testChannel_.Start([this](const std::string& command) { return HandleTestCommand(command); });
  }
  return true;
}

std::string AppController::HandleTestCommand(const std::string& command) {
  if (command == "ping") {
    return "pong\n";
  }
  if (command == "state") {
    // T0.7 阶段只有"待机 / 占位遮罩可见"两种状态，T1.10 接入真实状态机
    return std::string("state=") + (overlayHost_.IsVisible() ? "Overlay" : "Idle") + "\n";
  }
  if (command == "hover") {
    // 悬停命中结果与上次重算耗时（T1.2c 的 16ms 门禁靠它上报）
    const Rect& hover = overlayHost_.hover();
    return "hover=" + std::to_string(hover.x) + "," + std::to_string(hover.y) + "," +
           std::to_string(hover.w) + "," + std::to_string(hover.h) +
           " ms=" + std::to_string(overlayHost_.lastHitTestMs()) + "\n";
  }
  if (command == "quit") {
    Quit();
    return "ok\n";
  }
  return "unknown\n";
}

void AppController::DestroyMessageWindow() {
  testChannel_.Stop();
  hotkey_.Unregister();
  tray_.Destroy();
  if (messageWindow_ != nullptr) {
    HWND window = messageWindow_;
    messageWindow_ = nullptr;
    ::DestroyWindow(window);
  }
}

void AppController::Quit() {
  quitRequested_ = true;
  if (messageWindow_ != nullptr) {
    ::PostMessageW(messageWindow_, kMsgQuit, 0, 0);
  } else {
    EventLoop::PostQuitToCurrentThread(0);
  }
}

int AppController::Run() {
  while (true) {
    if (!loop_.Pump()) {
      break;
    }
    const WakeReason reason = loop_.Wait(nullptr, 200);
    if (reason == WakeReason::Quit) {
      // 让 Pump 消费掉 WM_QUIT 并设置退出标记
      continue;
    }
  }
  DestroyMessageWindow();
  return 0;
}

}  // namespace xcap

