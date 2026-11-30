#include "AppController.h"

#include <dwmapi.h>

#include <chrono>
#include <cstdio>

#include "FileNameGenerator.h"
#include "HotkeyRules.h"
#include "StartupPolicy.h"
#include "app/AppMessages.h"
#include "capture/WindowHitTest.h"
#include "infra/ConfigStoreWin.h"
#include "infra/Log.h"
#include "infra/PathsWin.h"
#include "infra/ShellOpen.h"
#include "output/ImageCodecWic.h"
#include "output/SaveService.h"

namespace xcap {
namespace {

// 测试通道命令的跨线程载体：管道线程 → UI 线程 → 回填响应
struct TestCommandContext {
  const std::string* command = nullptr;
  std::string response;
};

// 配置里的文件名前缀是 UTF-8；保存对话框与磁盘 API 需要宽字符
std::wstring Utf8ToWide(const std::string& text) {
  if (text.empty()) {
    return std::wstring();
  }
  const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
  if (size <= 0) {
    return std::wstring();
  }
  std::wstring wide(static_cast<size_t>(size), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
  return wide;
}

// HotkeySpec（core 的布尔修饰键）→ RegisterHotKey 的 MOD_* 位
UINT ModifiersOf(const HotkeySpec& spec) {
  UINT modifiers = 0;
  if (spec.ctrl) {
    modifiers |= kModControl;
  }
  if (spec.alt) {
    modifiers |= kModAlt;
  }
  if (spec.shift) {
    modifiers |= kModShift;
  }
  if (spec.win) {
    modifiers |= kModWin;
  }
  return modifiers;
}

// 悬浮条键帽提示的写法："Ctrl Shift A"（每段一个键帽）
std::wstring FloatBarHotkeyText(const HotkeySpec& spec) {
  std::wstring text = FormatHotkeyText(spec);
  for (wchar_t& ch : text) {
    if (ch == L'+') {
      ch = L' ';
    }
  }
  return text;
}

// 单调毫秒时钟：滚轮去抖/节流都只看它，不受系统时间调整影响
long long NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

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
    case WM_TIMER:
      if (wParam == kLongShotTimerId) {
        OnLongShotTimer();
        return 0;
      }
      break;
    case kMsgTestCommand: {
      // 管道线程把命令甩到这里执行；执行完它才拿到响应返回客户端
      auto* context = reinterpret_cast<TestCommandContext*>(lParam);
      if (context != nullptr && context->command != nullptr) {
        context->response = HandleTestCommand(*context->command);
      }
      return 0;
    }
    case kMsgQuit:
      RequestQuit();
      return 0;
    case WM_CLOSE:
      RequestQuit();
      return 0;
    case kTrayIcon:
      // 左键＝直接截图（PRD §7.6：1.0 不提供切换项）；右键＝弹出菜单
      switch (LOWORD(lParam)) {
        case WM_LBUTTONUP:
          ActivateOverlay();
          return 0;
        case WM_RBUTTONUP:
          ShowTrayMenu();
          return 0;
        default:
          return 0;
      }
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
  // 开机自启用 --minimized 启动：只常驻托盘，不铺遮罩（C-39 的例外）
  const bool minimizedMode = commandLine.find(L"--minimized") != std::wstring::npos;
  {
    wchar_t modulePath[MAX_PATH] = {};
    const DWORD length = ::GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
      executablePath_ = modulePath;
    }
  }
  if (!RegisterWindowClass()) {
    SPDLOG_ERROR("注册消息窗口类失败 error={}", ::GetLastError());
    return false;
  }
  messageWindow_ = ::CreateWindowExW(0, kMessageWindowClass, kAppWindowTitle, WS_POPUP, 0, 0, 0, 0,
                                     nullptr, nullptr, instance_, this);
  if (messageWindow_ == nullptr) {
    SPDLOG_ERROR("创建消息窗口失败 error={}", ::GetLastError());
    return false;
  }
  if (!tray_.Create(messageWindow_, kTrayIcon, kTrayIconId)) {
    // 托盘图标缺失不影响截图主流程（热键仍可用），因此只告警
    SPDLOG_WARN("添加托盘图标失败 error={}", ::GetLastError());
  }

  // 真实遮罩：每屏一个快照窗；热键唤起、Esc 静默退回托盘
  overlayHost_.Initialize(instance_, &captureRouter_);

  // 配置：读不到或损坏就用默认，不让用户因为配置文件而打不开程序
  configPath_ = DefaultConfigPath();
  configExistedAtStartup_ = ::GetFileAttributesW(configPath_.c_str()) != INVALID_FILE_ATTRIBUTES;
  const Result<Config> loaded = LoadConfigFromFile(configPath_);
  if (loaded.IsErr()) {
    SPDLOG_WARN("读取配置失败，使用默认配置 路径={} 错误码={}", xcap::ToUtf8(configPath_),
                static_cast<int>(loaded.error()));
  }
  config_ = loaded.IsOk() ? loaded.value() : ConfigDefaults();
  SPDLOG_INFO("配置就绪 路径={} 格式={} 前缀={}", xcap::ToUtf8(configPath_),
              SaveFormatExtension(config_.format), config_.namePrefix);

  // 按配置恢复上次保存的快捷键；非法/系统保留组合回默认，别让手改配置把程序卡在无热键状态
  HotkeySpec savedHotkey;
  if (!ParseHotkeyText(Utf8ToWide(config_.hotkey), savedHotkey) ||
      CheckHotkey(savedHotkey).problem != HotkeyProblem::None) {
    SPDLOG_WARN("配置里的快捷键不可用，回退默认 值={}", config_.hotkey);
    savedHotkey = HotkeySpec{};
    savedHotkey.ctrl = true;
    savedHotkey.shift = true;
    savedHotkey.vk = static_cast<unsigned int>('A');
    config_.hotkey = kDefaultHotkey;
  }
  hotkeyMods_ = ModifiersOf(savedHotkey);
  hotkeyVk_ = savedHotkey.vk;

  // 开机自启以注册表实际值为准回显：用户可能手工删了/改了 Run 项
  if (config_.autoStart != autoStart_.IsEnabledFor(executablePath_)) {
    SPDLOG_INFO("开机自启状态与配置不一致，按注册表实际值回显 配置={} 注册表={}",
                config_.autoStart ? 1 : 0, autoStart_.IsEnabledFor(executablePath_) ? 1 : 0);
    config_.autoStart = autoStart_.IsEnabledFor(executablePath_);
  }

  // 悬浮条：左侧键帽提示取当前组合（配置里可能已经不是 Ctrl+Shift+A）
  overlayHost_.InitializeFloatBar(FloatBarHotkeyText(savedHotkey));
  if (FloatBar* floatBar = overlayHost_.floatBar(); floatBar != nullptr) {
    floatBar->SetOnButton([this](int index) {
      if (index == 1) {
        // 长截图：已在决策态就直接沿用选区进 P05；否则先唤起抓取态，选定区域后直接开始
        if (session_.state() == SessionState::Decision && !overlayHost_.selection().Empty()) {
          EnterLongShot();
        } else {
          pendingLongShot_ = true;
          ActivateOverlay();
        }
      }
      // 点过悬浮条后焦点会落到它身上，不抢回遮罩 Esc/Enter 就失灵
      overlayHost_.FocusOverlay();
    });
  }

  // 决策条与 Toast：点按钮/按 Enter 都走同一条动作路径
  if (!decisionRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化决策条渲染器失败");
  }
  decisionBar_.Create(instance_, &decisionRenderer_);
  decisionBar_.SetOnButton([this](int index) { ApplyDecisionAction(index); });
  // 决策条上的右键/双击也当取消处理（验收问题 7）
  decisionBar_.SetOnDismiss([this]() { DismissSession(); });
  if (!toastRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化 Toast 渲染器失败");
  }
  toast_.Create(instance_, &toastRenderer_);

  // 快捷键冲突弹窗（原型 P08）：启动时热键被占用就弹出来，别让用户以为程序没反应
  if (!conflictRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化冲突弹窗渲染器失败");
  }
  if (!conflictDialog_.Create(instance_, &conflictRenderer_)) {
    SPDLOG_ERROR("创建快捷键冲突弹窗失败");
  }
  conflictDialog_.SetOnCancel([this]() {
    // 取消＝收进托盘：托盘图标仍在，只是快捷键不可用
    SPDLOG_INFO("快捷键冲突：取消，应用留在托盘");
    conflictDialog_.Hide();
  });
  conflictDialog_.SetOnModify([this]() {
    // 改键落到设置页：直接进入录制态，用户按一下新组合就能试占（PRD §7.7 / T3.6b）
    SPDLOG_INFO("快捷键冲突：用户选择修改快捷键");
    conflictDialog_.Hide();
    ShowSettings();
    settingsWindow_.StartRecording();
  });

  // 托盘菜单（原型 P06）：右键图标弹出，六项动作在这里分发
  if (!menuRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化托盘菜单渲染器失败");
  }
  if (!trayMenu_.Create(instance_, &menuRenderer_)) {
    SPDLOG_ERROR("创建托盘菜单失败");
  }
  trayMenu_.SetOnActivate([this](TrayCommand command) { HandleTrayCommand(command); });
  trayMenu_.SetOnDismiss([]() { SPDLOG_INFO("托盘菜单收起"); });

  // 设置窗（原型 P07）：不透明窗 + 独立渲染器（后续放原生 EDIT 输入前缀，分层窗做不到）
  if (!settingsRenderer_.Initialize(D2D1_ALPHA_MODE_IGNORE)) {
    SPDLOG_ERROR("初始化设置窗渲染器失败");
  }
  if (!settingsWindow_.Create(instance_, &settingsRenderer_)) {
    SPDLOG_ERROR("创建设置窗失败");
  }
  settingsWindow_.SetOnClose([this]() { CloseSettings(); });
  // 录制到新组合：先按规则校验，再真实试注册（设置窗期间自身热键是挂起的），
  // 成功才落库；占用则回滚旧组合并让窗口红字说明
  settingsWindow_.SetOnHotkeyRecorded([this](const std::wstring& text) -> bool {
    HotkeySpec spec;
    if (!ParseHotkeyText(text, spec)) {
      settingsWindow_.ShowHotkeyTipError(L"无法识别的组合键");
      return false;
    }
    const HotkeyCheck check = CheckHotkey(spec);
    if (check.problem != HotkeyProblem::None) {
      settingsWindow_.ShowHotkeyTipError(DescribeHotkeyProblem(check.problem));
      return false;
    }
    const UINT modifiers = ModifiersOf(spec);
    const Result<void> probe = hotkey_.TryRegister(modifiers, spec.vk);
    if (probe.IsErr()) {
      std::wstring message = L"该组合已被其他程序占用，未保存，沿用原组合";
      if (check.owner[0] != '\0') {
        message = L"该组合常被 " + Utf8ToWide(check.owner) + L" 占用，未保存，沿用原组合";
      }
      SPDLOG_WARN("快捷键试注册失败 {} 占用者={}", xcap::ToUtf8(text), check.owner);
      settingsWindow_.ShowHotkeyTipError(message);
      return false;
    }
    // 探测成功也先释放：设置窗打开期间不响应自身热键（PRD §7.7），关闭时统一注册
    hotkey_.Unregister();
    hotkeyRegistered_ = false;
    hotkeyMods_ = modifiers;
    hotkeyVk_ = spec.vk;
    config_.hotkey = ToUtf8(text);
    PersistConfig();
    if (FloatBar* bar = overlayHost_.floatBar(); bar != nullptr) {
      bar->SetHotkeyText(FloatBarHotkeyText(spec));
    }
    SPDLOG_INFO("快捷键试注册成功并已保存 {}", xcap::ToUtf8(text));
    return true;
  });
  // 开机自启：真实写 HKCU\Run；失败回滚开关并提示（T3.4c）
  settingsWindow_.SetOnAutoStartToggled([this](bool enabled) {
    const Result<void> applied =
        enabled ? autoStart_.Enable(executablePath_) : autoStart_.Disable();
    if (applied.IsErr()) {
      SPDLOG_WARN("开机自启{}失败 错误码={}", enabled ? "开启" : "关闭",
                  static_cast<int>(applied.error()));
      // 开关是乐观翻转的：按注册表实际值重画，把它拨回去
      settingsWindow_.Update(MakeSettingsViewState());
      ShowToast(ToastKind::Failed, enabled ? L"开机自启未能开启" : L"开机自启未能关闭",
                L"注册表写入被系统拒绝");
      return;
    }
    config_.autoStart = enabled;
    PersistConfig();
  });
  settingsWindow_.SetOnFormatChanged([this](SaveFormat format) {
    config_.format = format;
    PersistConfig();
  });
  settingsWindow_.SetOnSuffixChanged([this](SuffixMode mode) {
    config_.suffix = mode;
    PersistConfig();
  });
  // 前缀：窗口已清洗（非法/空回退默认、截断 20 字符），这里只收最终值
  settingsWindow_.SetOnPrefixCommitted([this](const std::wstring& text) {
    config_.namePrefix = ToUtf8(text);
    PersistConfig();
  });
  // 恢复默认（原型 P07 页脚按钮）：五项回默认并立即保存；自启项同时从注册表撤销
  settingsWindow_.SetOnResetDefaults([this]() {
    if (autoStart_.IsEnabledFor(executablePath_)) {
      const Result<void> removed = autoStart_.Disable();
      if (removed.IsErr()) {
        SPDLOG_WARN("恢复默认：撤销开机自启失败 错误码={}", static_cast<int>(removed.error()));
      }
    }
    config_ = ResetConfigToDefaults(config_);  // 保留上次保存目录
    hotkeyMods_ = kModControl | kModShift;
    hotkeyVk_ = static_cast<UINT>('A');
    settingsWindow_.CancelRecording();
    settingsWindow_.Update(MakeSettingsViewState());
    PersistConfig();
    SPDLOG_INFO("设置：已恢复默认并保存");
  });

  // 长截图浮层（T2.4）按需创建：常驻态不占 D2D 设备与 DirectWrite 缓存（T4.1b 内存预算）
  // 上次异常退出的分片残留：启动即清扫（T2.2c / 技术方案 §7.3）
  SweepStaleFrameDirs(std::filesystem::path(TempWorkDir()));

  // 会话事件全部喂给状态机：退出走 Cancel（迁移到待机时自动释放截图资源）
  overlayHost_.SetOnDismiss([this]() { DismissSession(); });
  overlayHost_.SetOnHoverChanged([this](const Rect& hover) {
    if (!hover.Empty()) {
      session_.Dispatch(SessionEvent::HoverMove);
    }
  });
  // 决策态下拖动选区：决策条按新选区重新摆位（回到布局锚点后跟随移动）
  overlayHost_.SetOnSelectionChanged([this](const Rect& selection) {
    if (session_.state() == SessionState::Decision && !selection.Empty()) {
      ShowDecisionBar();
    }
  });
  overlayHost_.SetOnPointer([this](UINT message, WPARAM, Point) {
    // 决策态下遮罩不接收指针事件（验收问题 6）：既不能重新框选，也不能把选区清掉退回悬停
    if (session_.state() == SessionState::Decision) {
      return;
    }
    if (message == WM_LBUTTONDOWN) {
      pointerDown_ = true;
      // 记下按下前的命中目标：遮罩内部会先清空 hover，必须取它保存的按下瞬间目标
      hoverBeforeDown_ = overlayHost_.hoverAtDown();
      session_.Dispatch(SessionEvent::PrimaryDown);
    } else if (message == WM_LBUTTONUP && pointerDown_) {
      pointerDown_ = false;
      // 遮罩内部已判定过阈值：Decided＝有效框选，None＝误触回退
      const bool large = overlayHost_.dragPhase() == OverlayHost::DragPhase::Decided;
      if (large) {
        session_.Dispatch(SessionEvent::PrimaryUpLarge);
        if (session_.state() == SessionState::Decision) {
          if (pendingLongShot_) {
            pendingLongShot_ = false;
            EnterLongShot();
          } else {
            ShowDecisionBar();
          }
        }
        return;
      }
      // 单击未拖动：按唤起/悬停时的目标（窗口、桌面或任务栏）确定选区（原型 P01 → P04）
      session_.Dispatch(SessionEvent::PrimaryUpTiny);
      SelectByHover();
    }
  });
  overlayHost_.SetOnKey(
      [this](UINT virtualKey, bool ctrl) { HandleShortcutKey(virtualKey, ctrl); });

  if (hotkey_.Initialize(messageWindow_, 1)) {
    hotkey_.SetOnPressed([this]() {
      if (overlayHost_.IsVisible()) {
        DismissSession();
      } else {
        ActivateOverlay();
      }
    });
    const Result<void> registered = hotkey_.Register(hotkeyMods_, hotkeyVk_);
    hotkeyRegistered_ = registered.IsOk();
    if (registered.IsErr()) {
      // F03：热键被别人占用时托盘仍可用，因此只告警不阻断启动
      SPDLOG_WARN("注册全局热键 {} 失败 原因={}", config_.hotkey,
                  registered.error() == ErrorCode::HotkeyConflict ? "已被其他程序占用" : "系统拒绝");
    } else {
      SPDLOG_INFO("全局热键已注册 {}", config_.hotkey);
    }
  } else {
    SPDLOG_ERROR("初始化热键服务失败");
  }

  // 测试模式才开启控制通道：正常使用时不监听任何 IPC
  if (testMode_) {
    // 管道服务线程只收发字节，命令本身要切到 UI 线程执行：
    // RegisterHotKey/窗口显示都要求创建窗口的线程，跨线程调会拿到 ERROR_WINDOW_OF_OTHER_THREAD
    if (!testChannel_.Start([this](const std::string& command) {
          TestCommandContext context{&command, "unknown\n"};
          ::SendMessageW(messageWindow_, kMsgTestCommand, 0,
                         reinterpret_cast<LPARAM>(&context));
          return context.response;
        })) {
      SPDLOG_WARN("启动测试控制通道失败");
    } else {
      SPDLOG_INFO("测试控制通道已启动 pipe={}", xcap::ToUtf8(TestChannel::PipeName()));
    }
  }
  SPDLOG_INFO("应用就绪 显示器={} 屏幕={}x{}", overlayHost_.monitors().size(),
              overlayHost_.monitors().empty() ? 0 : overlayHost_.monitors().front().physicalBounds.w,
              overlayHost_.monitors().empty() ? 0 : overlayHost_.monitors().front().physicalBounds.h);

  // 启动策略（C-39）：热键可用 → 直接进截图遮罩（等同按了快捷键）；
  // 被别的程序占用 → 弹原型 P08 的冲突提示，而不是静默待在托盘让用户以为程序没反应
  StartupContext startup;
  startup.testMode = testMode_;
  startup.hotkeyRegistered = hotkeyRegistered_;
  startup.minimized = minimizedMode;
  // 开机自启被最小化时不要在登录时弹 P08：安静留在托盘，托盘仍可截图
  if (!hotkeyRegistered_ && !testMode_ && !minimizedMode) {
    SPDLOG_WARN("启动时快捷键被占用：弹出冲突提示");
    const std::vector<MonitorInfo>& monitors = overlayHost_.monitors();
    if (!monitors.empty()) {
      conflictDialog_.Show(monitors.front(), Utf8ToWide(config_.hotkey));
    }
  } else if (ShouldInvokeOverlayOnStartup(startup)) {
    if (!configExistedAtStartup_) {
      // 首次启动落一份默认配置，后续启动直接按它来
      const Result<void> saved = SaveConfigToFile(configPath_, config_);
      if (saved.IsErr()) {
        SPDLOG_WARN("首次启动写默认配置失败 错误码={}", static_cast<int>(saved.error()));
      }
    }
    SPDLOG_INFO("启动即进入截图遮罩（等同按下快捷键）");
    ActivateOverlay();
  }
  return true;
}

std::string AppController::HandleTestCommand(const std::string& command) {
  if (command == "ping") {
    return "pong\n";
  }
  if (command == "state") {
    return std::string("state=") + SessionStateName(session_.state()) + "\n";
  }
  if (command == "hover") {
    // 悬停命中结果与上次重算耗时（T1.2c 的 16ms 门禁靠它上报）
    const Rect& hover = overlayHost_.hover();
    return "hover=" + std::to_string(hover.x) + "," + std::to_string(hover.y) + "," +
           std::to_string(hover.w) + "," + std::to_string(hover.h) +
           " ms=" + std::to_string(overlayHost_.lastHitTestMs()) + "\n";
  }
  if (command == "selection") {
    // 当前选区（唤起后必须为空：不记忆上次框选）
    const Rect& selection = overlayHost_.selection();
    return "selection=" + std::to_string(selection.x) + "," + std::to_string(selection.y) + "," +
           std::to_string(selection.w) + "," + std::to_string(selection.h) + "\n";
  }
  if (command == "bar") {
    // 决策条卡片矩形（物理像素）：E2E 需要在条上点右键/双击验证"取消"语义（T1.12f）
    const Rect& bar = decisionBar_.physicalRect();
    return "bar=" + std::to_string(bar.x) + "," + std::to_string(bar.y) + "," +
           std::to_string(bar.w) + "," + std::to_string(bar.h) + "\n";
  }
  if (command == "click") {
    // 模拟"单击未拖动"：按下时取当前命中，抬起即按命中目标进入决策态
    hoverBeforeDown_ = overlayHost_.hover();
    session_.Dispatch(SessionEvent::PrimaryDown);
    session_.Dispatch(SessionEvent::PrimaryUpTiny);
    SelectByHover();
    return std::string("state=") + SessionStateName(session_.state()) + "\n";
  }
  // ---- 以下命令仅测试模式可用：模拟用户操作，驱动真实动作路径 ----
  if (command == "activate") {
    ActivateOverlay();
    return std::string("state=") + SessionStateName(session_.state()) + "\n";
  }
  if (command.rfind("drag=", 0) == 0) {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    if (::sscanf_s(command.c_str() + 5, "%d,%d,%d,%d", &x, &y, &w, &h) != 4) {
      return "bad-args\n";
    }
    overlayHost_.SetSelection(Rect{x, y, w, h});
    session_.Dispatch(SessionEvent::PrimaryDown);
    session_.Dispatch(SessionEvent::PrimaryUpLarge);
    if (session_.state() == SessionState::Decision) {
      ShowDecisionBar();
    }
    return std::string("state=") + SessionStateName(session_.state()) + "\n";
  }
  if (command.rfind("key=", 0) == 0) {
    const std::string key = command.substr(4);
    if (key == "enter") {
      HandleShortcutKey(VK_RETURN, false);
    } else if (key == "esc") {
      HandleShortcutKey(VK_ESCAPE, false);
    } else if (key == "ctrl+s") {
      HandleShortcutKey('S', true);
    } else {
      return "bad-key\n";
    }
    return std::string("state=") + SessionStateName(session_.state()) + "\n";
  }
  if (command == "longshot") {
    EnterLongShot();
    return std::string("active=") + (longShotActive_ ? "1" : "0") +
           " frames=" + std::to_string(stitch_ != nullptr ? stitch_->frameCount() : 0) +
           " height=" + std::to_string(stitch_ != nullptr ? stitch_->totalHeight() : 0) + "\n";
  }
  if (command == "longshot-state") {
    std::string reply = std::string("active=") + (longShotActive_ ? "1" : "0") + "\n";
    reply += "paused=" + std::string(longShotPaused_ ? "1" : "0") + "\n";
    reply += "frames=" + std::to_string(stitch_ != nullptr ? stitch_->frameCount() : 0) + "\n";
    reply += "height=" + std::to_string(stitch_ != nullptr ? stitch_->totalHeight() : 0) + "\n";
    reply += "pill=" + xcap::ToUtf8(statePill_.text()) + "\n";
    reply += "preview=" + std::string(previewBar_.IsVisible() ? "1" : "0") + "\n";
    reply += "decision=" + std::string(decisionBar_.IsVisible() ? "1" : "0") + "\n";
    return reply;
  }
  if (command.rfind("longshot-scroll=", 0) == 0) {
    // 模拟滚轮：走与真实钩子相同的转发 + 去抖路径（E2E 无法稳定注入全局滚轮）
    const int delta = std::atoi(command.c_str() + 16);
    scrollDriver_.HandleWheel(delta, LongShotCenter());
    return std::string("wheel=") + std::to_string(delta) + "\n";
  }
  if (command == "longshot-capture") {
    // 跳过 100ms 去抖直接抓一帧：E2E 需要确定性节奏
    CaptureLongFrame();
    return "height=" + std::to_string(stitch_ != nullptr ? stitch_->totalHeight() : 0) + " frames=" +
           std::to_string(stitch_ != nullptr ? stitch_->frameCount() : 0) + "\n";
  }
  if (command == "longshot-exit") {
    ExitLongShot(true);
    return std::string("state=") + SessionStateName(session_.state()) + "\n";
  }
  if (command == "longshot-close") {
    ExitLongShot(false);
    return "ok\n";
  }
  if (command == "quit") {
    Quit();
    return "ok\n";
  }
  if (command == "tray") {
    // 弹出托盘菜单并回传菜单与六项矩形：E2E 在真实窗口上点项（T3.1d）
    ShowTrayMenu();
    std::string reply = "visible=" + std::to_string(trayMenu_.IsVisible() ? 1 : 0) + "\n";
    const RectF& menuRect = trayMenu_.physicalRect();
    reply += "menu=" + std::to_string(static_cast<int>(menuRect.x)) + "," +
             std::to_string(static_cast<int>(menuRect.y)) + "," +
             std::to_string(static_cast<int>(menuRect.w)) + "," +
             std::to_string(static_cast<int>(menuRect.h)) + "\n";
    for (int i = 0; i < static_cast<int>(TrayMenu::kItemCount); ++i) {
      const Rect item = trayMenu_.ButtonRectForTest(i);
      reply += "item" + std::to_string(i) + "=" + std::to_string(item.x) + "," +
               std::to_string(item.y) + "," + std::to_string(item.w) + "," +
               std::to_string(item.h) + "\n";
    }
    return reply;
  }
  if (command == "tray-hide") {
    trayMenu_.Hide();
    return "ok\n";
  }
  if (command == "settings") {
    // 打开设置窗并回传关键矩形：E2E 用真实鼠标点关闭按钮/控件
    ShowSettings();
    std::string reply = "visible=" + std::to_string(settingsWindow_.IsVisible() ? 1 : 0) + "\n";
    const RectF& windowRect = settingsWindow_.physicalRect();
    reply += "window=" + std::to_string(static_cast<int>(windowRect.x)) + "," +
             std::to_string(static_cast<int>(windowRect.y)) + "," +
             std::to_string(static_cast<int>(windowRect.w)) + "," +
             std::to_string(static_cast<int>(windowRect.h)) + "\n";
    const Rect close = settingsWindow_.CloseButtonRectForTest();
    reply += "close=" + std::to_string(close.x) + "," + std::to_string(close.y) + "," +
             std::to_string(close.w) + "," + std::to_string(close.h) + "\n";
    const int rows[5][2] = {{0, 0}, {1, 0}, {1, 1}, {2, 0}, {2, 1}};
    for (int i = 0; i < 5; ++i) {
      const Rect control = settingsWindow_.ControlRectForTest(rows[i][0], rows[i][1]);
      reply += "control" + std::to_string(i) + "=" + std::to_string(control.x) + "," +
               std::to_string(control.y) + "," + std::to_string(control.w) + "," +
               std::to_string(control.h) + "\n";
    }
    return reply;
  }
  if (command == "settings-close") {
    CloseSettings();
    return "ok\n";
  }
  if (command == "settings-record") {
    // E2E/真机脚本用：直接进入录制态（真实点击在后台进程上会被系统当成"激活窗口"吃掉）
    settingsWindow_.StartRecording();
    return std::string("recording=") + (settingsWindow_.IsRecording() ? "1" : "0") + "\n";
  }
  return "unknown\n";
}

void AppController::ActivateOverlay() {
  if (!session_.Dispatch(SessionEvent::Activate)) {
    return;
  }
  HideDecisionBar();
  const bool captured = overlayHost_.Show();
  if (!captured) {
    // A5：至少一块屏抓不到画面时不把黑遮罩留给用户，直接提示并退回待机
    SPDLOG_WARN("唤起失败：至少一块屏幕抓屏失败");
    DismissSession();
    ShowToast(ToastKind::Failed, L"无法获取屏幕画面", L"请检查显卡驱动或远程桌面环境");
    return;
  }
  // 唤起瞬间就按当前光标命中：窗口 → 该窗口；桌面 → 整个虚拟桌面（含任务栏）
  overlayHost_.RefreshHoverFromCursor();
  const Rect& hover = overlayHost_.hover();
  SPDLOG_INFO("唤起遮罩 屏幕={} 命中=({},{},{}x{})", overlayHost_.monitors().size(), hover.x, hover.y,
              hover.w, hover.h);
}

void AppController::DismissSession() {
  SPDLOG_INFO("退出截图 状态={}", SessionStateName(session_.state()));
  // 长截图会话结束：停钩子、删分片临时目录（已保存/复制的产物在别处）
  ExitLongShot(false);
  pendingLongShot_ = false;
  HideDecisionBar();
  overlayHost_.Hide();
  overlayHost_.SetSelection(Rect{});
  overlayHost_.SetHover(Rect{});
  session_.Dispatch(SessionEvent::Cancel);
}

void AppController::SelectByHover() {
  if (hoverBeforeDown_.Empty() || !session_.Dispatch(SessionEvent::ClickNoDrag)) {
    return;
  }
  overlayHost_.SetSelection(hoverBeforeDown_);
  SPDLOG_INFO("单击选中 ({},{},{}x{})", hoverBeforeDown_.x, hoverBeforeDown_.y, hoverBeforeDown_.w,
              hoverBeforeDown_.h);
  if (pendingLongShot_) {
    pendingLongShot_ = false;
    EnterLongShot();
    return;
  }
  ShowDecisionBar();
}

void AppController::ShowDecisionBar() {
  const Rect& selection = overlayHost_.selection();
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (selection.Empty() || anchor == nullptr) {
    return;
  }
  // 决策态拖动选区时这里会被逐次调用，只在首次进入决策态记一行
  if (!decisionBar_.IsVisible()) {
    SPDLOG_INFO("进入决策态 选区=({},{},{}x{})", selection.x, selection.y, selection.w, selection.h);
  }
  decisionBar_.Show(*anchor, selection, CurrentSizeText());
}

std::wstring AppController::CurrentSizeText() const {
  const Rect& selection = overlayHost_.selection();
  if (longShotActive_ && stitch_ != nullptr) {
    return std::to_wstring(selection.w) + L" × " + std::to_wstring(stitch_->totalHeight());
  }
  return std::to_wstring(selection.w) + L" × " + std::to_wstring(selection.h);
}

Point AppController::LongShotCenter() const {
  const Rect& selection = overlayHost_.selection();
  return Point{selection.x + selection.w / 2, selection.y + selection.h / 2};
}

void AppController::HideDecisionBar() { decisionBar_.Hide(); }

// ---------------------------------------------------------------------------
// 长截图（T2.4/T2.6/T2.7）
// ---------------------------------------------------------------------------

void AppController::EnsureLongShotUi() {
  if (longShotUiReady_) {
    return;
  }
  longShotUiReady_ = true;
  // 三个浮层各自一套渲染器（D2D 的 DC 目标不可重入），首次进入长截图时才创建
  if (!previewRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化预览条渲染器失败");
  }
  if (!previewBar_.Create(instance_, &previewRenderer_)) {
    SPDLOG_ERROR("创建长截图预览条失败");
  }
  if (!guideRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化引导卡渲染器失败");
  }
  if (!guideCard_.Create(instance_, &guideRenderer_)) {
    SPDLOG_ERROR("创建长截图引导卡失败");
  }
  if (!pillRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化状态提示渲染器失败");
  }
  if (!statePill_.Create(instance_, &pillRenderer_)) {
    SPDLOG_ERROR("创建长截图状态提示失败");
  }
}

void AppController::EnterLongShot() {
  if (longShotActive_) {
    return;
  }
  const Rect selection = overlayHost_.selection();
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (selection.Empty() || anchor == nullptr) {
    ShowToast(ToastKind::Info, L"长截图", L"请先框选要采集的区域");
    return;
  }
  EnsureLongShotUi();
  // 同选区续拼（T2.5b）：切回普通截图再进长截图，帧数与累计高度都保留
  const bool reuseCache = longShotCached_ && stitch_ != nullptr && !stitch_->broken() &&
                          longShotSelection_ == selection;
  if (!reuseCache) {
    const Result<CapturedBitmap> first = overlayHost_.ComposeSelection();
    if (first.IsErr()) {
      SPDLOG_ERROR("长截图：首帧合成失败 错误码={}", static_cast<int>(first.error()));
      ShowToast(ToastKind::Failed, L"长截图失败", L"无法读取选区画面");
      return;
    }
    Bitmap frame;
    frame.width = first.value().width;
    frame.height = first.value().height;
    frame.pixels = first.value().pixels;
    stitchDir_ = std::filesystem::path(TempWorkDir()) /
                 ("cap_" + std::to_string(::GetTickCount64()));
    auto engine = std::make_unique<StitchEngine>(stitchDir_);
    if (!engine->Start(frame)) {
      SPDLOG_ERROR("长截图：首帧加入缓冲失败 尺寸={}x{}", frame.width, frame.height);
      ShowToast(ToastKind::Failed, L"长截图失败", L"无法建立拼接缓冲");
      return;
    }
    stitch_ = std::move(engine);
    longShotCached_ = true;
  }
  longShotSelection_ = selection;
  longShotActive_ = true;
  longShotPaused_ = false;
  tooLongWarned_ = false;

  session_.Dispatch(SessionEvent::DecideLongShot);
  overlayHost_.SetLongShot(true);
  // 遮罩挖洞/重绘会把自己提到置顶层最前：先把焦点抢回遮罩，再摆浮层，浮层才压得住遮罩
  overlayHost_.FocusOverlay();
  decisionBar_.SetLongMode(true);
  UpdateLongShotUi();
  // 引导卡只在首帧前出现（原型 P05 未滚动态）
  const bool needGuide = stitch_ != nullptr && stitch_->frameCount() <= 1;
  if (needGuide) {
    guideCard_.Show(*anchor, selection);
    guideShown_ = true;
  } else {
    guideCard_.Hide();
    guideShown_ = false;
  }
  statePill_.Hide();

  // 滚轮：区内拦截并转发给选区下的目标窗口，区外放行并提示
  scrollDriver_.SetCaptureArea(selection);
  scrollDriver_.SetTargetWindow(TargetWindowAt(LongShotCenter()));
  // 真机用真实滚轮注入（兼容自绘/子控件窗口），测试模式只用 PostMessage
  scrollDriver_.SetUseInjection(!testMode_);
  scrollDriver_.SetOnWheel(
      [this](int delta, Point point, bool inside) { OnLongShotWheel(delta, point, inside); });
  if (!scrollDriver_.Install()) {
    SPDLOG_WARN("长截图：滚轮钩子安装失败，改用测试通道/直接抓帧");
  }
  ResetScrollGate(scrollGate_);
  MarkCaptured(scrollGate_, NowMs());
  ::SetTimer(messageWindow_, kLongShotTimerId, 50, nullptr);
  SPDLOG_INFO("进入长截图 选区=({},{},{}x{}) 目标窗口=0x{:X} 续拼={}", selection.x, selection.y,
              selection.w, selection.h, reinterpret_cast<uintptr_t>(scrollDriver_.targetWindow()),
              needGuide ? 0 : 1);
}

void AppController::ExitLongShot(bool keepCache) {
  if (!longShotActive_ && !longShotCached_) {
    return;
  }
  StopLongShotCapture();
  overlayHost_.SetLongShot(false);
  previewBar_.Hide();
  guideCard_.Hide();
  statePill_.Hide();
  decisionBar_.SetLongMode(false);
  longShotActive_ = false;
  longShotPaused_ = false;
  // CapLong/Scrolling → Decision：只切换视图，拼接数据按 keepCache 决定保留还是销毁
  session_.Dispatch(SessionEvent::SwitchToNormalShot);
  if (keepCache) {
    longShotCached_ = stitch_ != nullptr;
  } else {
    if (stitch_ != nullptr) {
      stitch_->Reset();
      stitch_.reset();
    }
    longShotCached_ = false;
    if (!stitchDir_.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(stitchDir_, ec);
      if (ec) {
        SPDLOG_WARN("清理长截图临时目录失败 路径={}", xcap::ToUtf8(stitchDir_.wstring()));
      }
      stitchDir_.clear();
    }
  }
  if (session_.state() == SessionState::Decision && !quitRequested_) {
    ShowDecisionBar();
  }
}

void AppController::StopLongShotCapture() {
  ::KillTimer(messageWindow_, kLongShotTimerId);
  scrollDriver_.Uninstall();
  scrollDriver_.SetOnWheel(nullptr);
}

void AppController::UpdateLongShotUi() {
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr || stitch_ == nullptr) {
    return;
  }
  const int frames = std::max(0, stitch_->frameCount() - 1);
  previewBar_.Show(*anchor, overlayHost_.selection(), frames);
  decisionBar_.Show(*anchor, overlayHost_.selection(), CurrentSizeText());
  if (frames > 0) {
    guideCard_.Hide();
    guideShown_ = false;
  }
}

void AppController::ShowLongShotPill(const std::wstring& text, PillKind kind) {
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr) {
    return;
  }
  statePill_.Show(*anchor, overlayHost_.selection(), text, kind);
}

void AppController::OnLongShotWheel(int delta, Point, bool inside) {
  if (!longShotActive_ || longShotPaused_) {
    return;
  }
  // 钩子回调已按采集区判定过；区外只提示，不打断当前采集
  if (!inside) {
    ShowLongShotPill(L"请在采集区内滚动", PillKind::Info);
    return;
  }
  if (statePill_.IsVisible() && statePill_.text() == L"请在采集区内滚动") {
    statePill_.Hide();
  }
  NoteWheel(scrollGate_, delta, NowMs());
}

void AppController::OnLongShotTimer() {
  if (!longShotActive_ || longShotPaused_ || capturing_) {
    return;
  }
  if (!ShouldCapture(scrollGate_, NowMs())) {
    return;
  }
  TakeCapture(scrollGate_, NowMs());
  CaptureLongFrame();
}

void AppController::CaptureLongFrame() {
  if (stitch_ == nullptr || capturing_ || overlayHost_.selection().Empty()) {
    return;
  }
  capturing_ = true;
  const Rect selection = overlayHost_.selection();
  const bool guideWasVisible = guideCard_.IsVisible();
  const bool pillWasVisible = statePill_.IsVisible();
  const std::wstring pillText = statePill_.text();
  const PillKind pillKind = statePill_.kind();
  bool appended = false;
  // 浮层若压在采集区里会被一起抓进长图：抓帧瞬间统一藏起来
  previewBar_.Hide();
  guideCard_.Hide();
  statePill_.Hide();
  decisionBar_.Hide();
  // 隐藏是异步的：不等 DWM 合成完，BitBlt 抓到的还是上一帧（浮层还在屏幕上）
  ::DwmFlush();
  const Result<CapturedScreen> shot = captureRouter_.capture().CaptureRect(selection);
  capturing_ = false;
  if (shot.IsErr()) {
    SPDLOG_WARN("长截图：抓帧失败 错误码={}", static_cast<int>(shot.error()));
    ShowLongShotPill(L"抓帧失败，请再滚动一次", PillKind::Warn);
  } else {
    Bitmap frame;
    frame.width = shot.value().bitmap.width;
    frame.height = shot.value().bitmap.height;
    frame.pixels = shot.value().bitmap.pixels;
    switch (stitch_->AddFrame(frame)) {
      case StitchStatus::Appended:
        appended = true;
        if (stitch_->totalHeight() > FrameBuffer::kMaxMemoryRows && !tooLongWarned_) {
          tooLongWarned_ = true;
          ShowLongShotPill(L"图片较大，继续拼接可能变慢", PillKind::Warn);
        }
        SPDLOG_INFO("长截图：追加一帧 累计={}px 帧数={}", stitch_->totalHeight(),
                    stitch_->frameCount());
        break;
      case StitchStatus::NoChange:
        if (stitch_->noChangeCount() >= stitch_->config().noChangeLimit) {
          ShowLongShotPill(L"已到内容末尾，可直接保存或复制", PillKind::Info);
        }
        break;
      case StitchStatus::Broken: {
        // 宁可中断提示「已保留前 N 屏」，也不静默拼错（技术方案 §7.2）
        const MatchOutcome debugMatch =
            MatchVerticalShift(stitch_->previous(), frame, stitch_->config().match);
        SPDLOG_WARN("长截图：拼接中断 最佳位移={} 分数={:.3f} 平均差={:.2f}", debugMatch.offset,
                    debugMatch.score, debugMatch.meanAbsDiff);
        ShowLongShotPill(L"已保留前 " + std::to_wstring(std::max(1, stitch_->frameCount() - 1)) +
                             L" 屏，可直接保存",
                         PillKind::Warn);
        longShotPaused_ = true;
        StopLongShotCapture();
        break;
      }
    }
  }
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr || stitch_ == nullptr) {
    return;
  }
  // 恢复浮层：预览条与决策条在长截图里常驻，引导卡只在首帧前
  previewBar_.Show(*anchor, selection, std::max(0, stitch_->frameCount() - 1));
  if (guideWasVisible && stitch_->frameCount() <= 1) {
    guideCard_.Show(*anchor, selection);
  }
  decisionBar_.Show(*anchor, selection, CurrentSizeText());
  // 旧提示（末尾/超长/区外）若这一帧没有新结论，恢复原样
  if (!statePill_.IsVisible() && pillWasVisible && !appended) {
    ShowLongShotPill(pillText, pillKind);
  }
}

bool AppController::BuildLongShotBitmap(CapturedBitmap* out) const {
  if (stitch_ == nullptr || stitch_->totalHeight() <= 0 || stitch_->buffer() == nullptr) {
    return false;
  }
  std::vector<uint32_t> pixels = stitch_->buffer()->Materialize();
  const int width = overlayHost_.selection().w;
  const int height = stitch_->totalHeight();
  if (width <= 0 || height <= 0 ||
      pixels.size() != static_cast<size_t>(width) * static_cast<size_t>(height)) {
    return false;
  }
  out->width = width;
  out->height = height;
  out->pixels = std::move(pixels);
  return true;
}

void AppController::ShowToast(ToastKind kind, const std::wstring& title,
                              const std::wstring& subtitle) {
  SPDLOG_INFO("提示 {} · {}", xcap::ToUtf8(title), xcap::ToUtf8(subtitle));
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr || overlayHost_.monitors().empty()) {
    toast_.Show(overlayHost_.monitors().empty() ? MonitorInfo{} : overlayHost_.monitors().front(),
                kind, title, subtitle);
    return;
  }
  toast_.Show(*anchor, kind, title, subtitle);
}

void AppController::ApplyDecisionAction(int index) {
  switch (static_cast<DecisionAction>(index)) {
    case DecisionAction::Confirm:
      CopySelectionToClipboard();
      break;
    case DecisionAction::Save:
      SaveSelectionToFile();
      break;
    case DecisionAction::Cancel:
      DismissSession();
      break;
    case DecisionAction::LongShot:
      if (longShotActive_) {
        // 长截图决策条的首键是「普通截图」：切回决策态但保留已拼帧（T2.5）
        SPDLOG_INFO("长截图切回普通截图（保留 {}px 待续拼）",
                    stitch_ != nullptr ? stitch_->totalHeight() : 0);
        ExitLongShot(true);
        overlayHost_.FocusOverlay();
        ShowDecisionBar();
      } else {
        // EnterLongShot 内部已把焦点与浮层层级一并处理好
        EnterLongShot();
      }
      break;
  }
}

void AppController::CopySelectionToClipboard() {
  CapturedBitmap image;
  if (longShotActive_) {
    if (!BuildLongShotBitmap(&image)) {
      ShowToast(ToastKind::Failed, L"复制失败", L"长图内容为空");
      return;
    }
  } else {
    const Result<CapturedBitmap> composed = overlayHost_.ComposeSelection();
    if (composed.IsErr()) {
      SPDLOG_ERROR("复制失败：合成选区画面失败 错误码={}", static_cast<int>(composed.error()));
      ShowToast(ToastKind::Failed, L"复制失败", L"无法合成选区画面");
      return;
    }
    image = composed.value();
  }
  const Result<void> copied = CopyBitmapToClipboard(image);
  if (copied.IsErr()) {
    SPDLOG_ERROR("复制失败：写剪贴板失败 尺寸={}x{} 错误码={}", image.width, image.height,
                 static_cast<int>(copied.error()));
    ShowToast(ToastKind::Failed, L"复制失败", L"剪贴板被占用，可改用保存");
    return;
  }
  SPDLOG_INFO("已复制到剪贴板 {}x{}", image.width, image.height);
  ShowToast(ToastKind::Success, L"已复制到剪贴板",
            std::to_wstring(image.width) + L" × " + std::to_wstring(image.height));
  ExitLongShot(false);
  HideDecisionBar();
  overlayHost_.Hide();
  session_.Dispatch(SessionEvent::ConfirmEnter);
}

std::wstring AppController::CreateDefaultSaveName() {
  SYSTEMTIME now{};
  ::GetLocalTime(&now);
  DateTime time;
  time.year = now.wYear;
  time.month = now.wMonth;
  time.day = now.wDay;
  time.hour = now.wHour;
  time.minute = now.wMinute;
  time.second = now.wSecond;
  const std::string directory = ResolveInitialSaveDirectory(config_);
  const std::vector<std::string> existing = ListFileNamesUtf8(Utf8ToWide(directory));
  const std::string name = MakeDefaultSaveFileName(config_, time, existing);
  return Utf8ToWide(name);
}

void AppController::SaveSelectionToFile() {
  CapturedBitmap image;
  if (longShotActive_) {
    if (!BuildLongShotBitmap(&image)) {
      ShowToast(ToastKind::Failed, L"保存失败", L"长图内容为空");
      return;
    }
  } else {
    const Result<CapturedBitmap> composed = overlayHost_.ComposeSelection();
    if (composed.IsErr()) {
      SPDLOG_ERROR("保存失败：合成选区画面失败 错误码={}", static_cast<int>(composed.error()));
      ShowToast(ToastKind::Failed, L"保存失败", L"无法合成选区画面");
      return;
    }
    image = composed.value();
  }
  SaveDialogOptions options;
  options.initialDirectory = Utf8ToWide(ResolveInitialSaveDirectory(config_));
  options.defaultFileName = CreateDefaultSaveName();
  options.format = config_.format;
  options.ownerWindow = overlayHost_.anchorWindowHandle();
  // 遮罩、悬浮条、决策条都是置顶窗：不先藏起来，系统另存为对话框会被压在最下面，
  // 用户看到的就是"按了 Ctrl+S / 保存没任何反应"（真机交互验收发现）
  HideDecisionBar();
  previewBar_.Hide();
  statePill_.Hide();
  guideCard_.Hide();
  overlayHost_.SetTemporarilyHidden(true);
  const Result<SaveDialogResult> chosen = ShowSaveDialog(options);
  overlayHost_.SetTemporarilyHidden(false);
  if (chosen.IsErr()) {
    if (chosen.error() == ErrorCode::SaveCanceled) {
      SPDLOG_INFO("另存为被取消，保持决策态");
      if (longShotActive_) {
        UpdateLongShotUi();
      } else {
        ShowDecisionBar();
      }
      return;  // 用户取消：会话保持在决策态，不提示失败
    }
    SPDLOG_ERROR("保存失败：打不开另存为对话框 错误码={}", static_cast<int>(chosen.error()));
    ShowDecisionBar();
    ShowToast(ToastKind::Failed, L"保存失败", L"无法打开另存为对话框");
    return;
  }
  const Result<void> saved =
      SaveScreenshot(image, chosen.value().path, chosen.value().format, &config_, configPath_);
  if (saved.IsErr()) {
    SPDLOG_ERROR("保存失败：写入目标文件失败 路径={} 错误码={}", xcap::ToUtf8(chosen.value().path),
                 static_cast<int>(saved.error()));
    ShowToast(ToastKind::Failed, L"保存失败", L"目标文件写入失败");
    return;
  }
  const size_t slash = chosen.value().path.find_last_of(L"\\/");
  const std::wstring fileName =
      slash == std::wstring::npos ? chosen.value().path : chosen.value().path.substr(slash + 1);
  SPDLOG_INFO("已保存 {}x{} → {}", image.width, image.height,
              xcap::ToUtf8(chosen.value().path));
  ShowToast(ToastKind::Success, L"已保存", fileName);
  ExitLongShot(false);
  HideDecisionBar();
  overlayHost_.Hide();
  session_.Dispatch(SessionEvent::ConfirmEnter);
}

void AppController::HandleShortcutKey(UINT virtualKey, bool ctrl) {
  SessionKey key = SessionKey::Enter;
  if (ctrl && virtualKey == 'S') {
    key = SessionKey::CtrlS;
  } else if (virtualKey == VK_RETURN) {
    key = SessionKey::Enter;
  } else if (virtualKey == VK_ESCAPE) {
    key = SessionKey::Esc;
  } else {
    return;
  }
  if (!KeyAllowed(session_.state(), key)) {
    return;
  }
  switch (key) {
    case SessionKey::Enter:
      CopySelectionToClipboard();
      break;
    case SessionKey::CtrlS:
      SaveSelectionToFile();
      break;
    case SessionKey::Esc:
    case SessionKey::RightClick:
      DismissSession();
      break;
  }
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

void AppController::RequestQuit() {
  SPDLOG_INFO("退出应用：释放快捷键与托盘");
  quitRequested_ = true;
  // 长截图采集中退出：先停钩子、删分片目录，别把临时帧留在 %TEMP%（T3.7c）
  ExitLongShot(false);
  pendingLongShot_ = false;
  DestroyMessageWindow();
  EventLoop::PostQuitToCurrentThread(0);
}

// 取光标所在屏；取不到就用第一块屏（托盘菜单与设置窗共用）
const MonitorInfo* MonitorUnderCursor(const std::vector<MonitorInfo>& monitors) {
  if (monitors.empty()) {
    return nullptr;
  }
  POINT cursor{};
  ::GetCursorPos(&cursor);
  for (const MonitorInfo& monitor : monitors) {
    const Rect& bounds = monitor.physicalBounds;
    if (cursor.x >= bounds.x && cursor.x < bounds.Right() && cursor.y >= bounds.y &&
        cursor.y < bounds.Bottom()) {
      return &monitor;
    }
  }
  return &monitors.front();
}

void AppController::PersistConfig() {
  const Result<void> saved = SaveConfigToFile(configPath_, config_);
  if (saved.IsErr()) {
    SPDLOG_WARN("保存配置失败 路径={} 错误码={}", xcap::ToUtf8(configPath_),
                static_cast<int>(saved.error()));
    ShowToast(ToastKind::Failed, L"设置未能保存", L"配置文件写入失败");
    return;
  }
  SPDLOG_INFO("配置已保存 格式={} 前缀={} 后缀={} 自启={}", SaveFormatExtension(config_.format),
              config_.namePrefix, SuffixModeName(config_.suffix), config_.autoStart ? 1 : 0);
}

SettingsViewState AppController::MakeSettingsViewState() {
  SettingsViewState state;
  state.hotkey = Utf8ToWide(config_.hotkey);
  // 开关显示注册表实际值：用户手改/删除 Run 项后界面不会骗人
  state.autoStart = autoStart_.IsEnabledFor(executablePath_);
  state.format = config_.format;
  state.prefix = Utf8ToWide(config_.namePrefix);
  state.suffix = config_.suffix;
  // 示例＝"现在按保存会得到的名字"：自增模式下也取真实的下一个序号，而不是写死样例
  state.example = CreateDefaultSaveName();
  return state;
}

void AppController::ShowSettings() {
  const MonitorInfo* anchor = MonitorUnderCursor(overlayHost_.monitors());
  if (anchor == nullptr) {
    SPDLOG_WARN("设置窗：没有可用显示器");
    return;
  }
  // PRD §7.7：设置窗打开期间暂停自身快捷键，否则按到当前组合会把遮罩盖到设置窗上、
  // 录制时还会抢走按键
  if (hotkeyRegistered_) {
    hotkey_.Unregister();
    hotkeyRegistered_ = false;
    SPDLOG_INFO("设置窗打开：暂停全局快捷键");
  }
  settingsWindow_.Show(*anchor, MakeSettingsViewState());
  SPDLOG_INFO("打开设置窗 屏={}", anchor->id);
}

void AppController::CloseSettings() {
  settingsWindow_.Hide();
  if (hotkeyRegistered_) {
    return;
  }
  const Result<void> restored = hotkey_.Register(hotkeyMods_, hotkeyVk_);
  hotkeyRegistered_ = restored.IsOk();
  if (restored.IsErr()) {
    // 关闭设置窗时组合可能已被别人抢走：按原型 P08 给「修改 / 取消」两条出路
    SPDLOG_WARN("设置窗关闭：恢复全局快捷键失败 错误码={}", static_cast<int>(restored.error()));
    const MonitorInfo* anchor = MonitorUnderCursor(overlayHost_.monitors());
    if (anchor != nullptr) {
      conflictDialog_.Show(*anchor, Utf8ToWide(config_.hotkey));
    }
    return;
  }
  SPDLOG_INFO("设置窗关闭：全局快捷键已恢复");
}

void AppController::ShowTrayMenu() {
  const std::vector<MonitorInfo>& monitors = overlayHost_.monitors();
  if (monitors.empty()) {
    SPDLOG_WARN("托盘菜单：没有可用显示器");
    return;
  }
  // 菜单弹在托盘图标所在的屏（按光标位置挑屏）
  const MonitorInfo* anchor = MonitorUnderCursor(monitors);
  if (anchor == nullptr) {
    return;
  }
  const RectF workArea = PhysicalToDip(anchor->physicalWork, *anchor);
  // 勾选态取注册表实际值（用户手改/删除 Run 项后菜单不能骗人）
  const bool autoStart = autoStart_.IsEnabledFor(executablePath_);
  trayMenu_.Show(*anchor, workArea, autoStart);
  SPDLOG_INFO("弹出托盘菜单 屏={} 自启勾选={}", anchor->id, autoStart ? 1 : 0);
}

void AppController::HandleTrayCommand(TrayCommand command) {
  switch (command) {
    case TrayCommand::Screenshot:
      ActivateOverlay();
      return;
    case TrayCommand::LongScreenshot:
      // 托盘长截图：唤起抓取态并标记"选定区域后直接开始"
      pendingLongShot_ = true;
      ActivateOverlay();
      return;
    case TrayCommand::OpenFolder: {
      // 成功不打扰用户（资源管理器自己会跳出来）；失败才提示（T3.5b）
      const OpenFolderResult opened = OpenScreenshotFolder(config_);
      if (!opened.opened) {
        ShowToast(ToastKind::Failed, L"打开截图文件夹失败", L"找不到可打开的本地目录");
      }
      return;
    }
    case TrayCommand::Settings:
      ShowSettings();
      return;
    case TrayCommand::ToggleAutoStart: {
      // 托盘项同样直接改注册表（与设置页开关一套逻辑），失败提示并保持原状
      const bool enabling = !autoStart_.IsEnabledFor(executablePath_);
      const Result<void> applied =
          enabling ? autoStart_.Enable(executablePath_) : autoStart_.Disable();
      if (applied.IsErr()) {
        SPDLOG_WARN("托盘切换开机自启失败 开启={} 错误码={}", enabling ? 1 : 0,
                    static_cast<int>(applied.error()));
        ShowToast(ToastKind::Failed, enabling ? L"开机自启未能开启" : L"开机自启未能关闭",
                  L"注册表写入被系统拒绝");
        return;
      }
      config_.autoStart = enabling;
      PersistConfig();
      SPDLOG_INFO("托盘菜单切换开机自启 {}", enabling ? "开启" : "关闭");
      return;
    }
    case TrayCommand::Exit:
      Quit();
      return;
  }
}

int AppController::Run() {
  while (true) {
    if (!loop_.Pump()) {
      break;
    }
    // Toast 的 3s 计时与进度条靠消息循环驱动（不额外开线程）
    toast_.Update();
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

