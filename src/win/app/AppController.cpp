#include "AppController.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <chrono>
#include <cstdio>
#include <fstream>

#include "FileNameGenerator.h"
#include "HotkeyRules.h"
#include "TrayToggle.h"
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

// 诊断用：把长截图抓到的整帧写成 32 位 BMP（行序自下而上，与 Bitmap 的 BGRA 内存序一致）。
// 只在 XCAP_LONGSHOT_DUMP 指定目录时调用，正常使用不产生任何磁盘写入
void WriteDumpBmp(const std::filesystem::path& path, const Bitmap& bitmap) {
  if (!bitmap.Valid()) {
    return;
  }
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file) {
    return;
  }
  BITMAPINFOHEADER info{};
  info.biSize = sizeof(BITMAPINFOHEADER);
  info.biWidth = bitmap.width;
  info.biHeight = bitmap.height;
  info.biPlanes = 1;
  info.biBitCount = 32;
  info.biCompression = BI_RGB;
  info.biSizeImage = static_cast<DWORD>(bitmap.width * bitmap.height * 4);
  BITMAPFILEHEADER header{};
  header.bfType = 0x4D42;  // "BM"
  header.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
  header.bfSize = header.bfOffBits + info.biSizeImage;
  file.write(reinterpret_cast<const char*>(&header), sizeof(header));
  file.write(reinterpret_cast<const char*>(&info), sizeof(info));
  for (int y = bitmap.height - 1; y >= 0; --y) {
    file.write(reinterpret_cast<const char*>(bitmap.pixels.data() +
                                             static_cast<size_t>(y) * static_cast<size_t>(bitmap.width)),
               static_cast<std::streamsize>(bitmap.width) * 4);
  }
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

// 点击遮罩会把它激活并抬到置顶层最前：把已经显示的浮层重新压回去。
// 只提 Z 序，不重算布局/重绘，也不重置用户拖动的偏移
void RaiseTopmost(HWND hwnd, bool visible) {
  if (hwnd != nullptr && visible) {
    ::SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  }
}

// 单调毫秒时钟：滚轮去抖/节流都只看它，不受系统时间调整影响
long long NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// 长截图横幅文案：引导与末尾两种状态要能被识别后收回，集中在这里
constexpr const wchar_t* kScrollHint = L"滚动鼠标滚轮开始长截图";
constexpr const wchar_t* kEndedText = L"已到内容末尾，可直接保存或复制";
// 滚动停顿判定：滚轮增量已清空且距最后一次滚轮超过它，才把抓帧期间藏起的浮层恢复。
// 取 800ms：连续/中速滚动时决策条保持隐藏、不反复隐藏又显示；停下后才重新出现
constexpr long long kFloatsRestoreMs = 800;

// 测试通道命令等 UI 线程派发的上限：退出时 UI 线程会 join 管道线程，
// 若管道线程无限等 UI 线程派发消息，两边就永久互等（死锁），这里只允许等这么久
constexpr DWORD kTestCommandTimeoutMs = 1000;

}  // namespace

AppController::~AppController() {
  // 工作线程必须先停：它回调里会 PostMessage 到消息窗口并写结果队列
  stitchWorker_.Reset();
  DestroyMessageWindow();
}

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
      if (wParam == kBannerTimerId) {
        // 超长/中断这类提示 3s 自动收起，不阻断采集
        HideBanner();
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
    case kMsgLongShotFrameDone:
      // 拼接线程只发通知，结果已经放在 pendingFrameOutcomes_ 里
      DrainFrameOutcomes();
      return 0;
    case kMsgLongShotWheel:
      // 钩子回调投递过来的滚轮：到这里才允许做转发/注入（含 SendInput 与切前台），
      // 在钩子回调里做会与系统输入路径互等，UI 线程卡死
      scrollDriver_.HandleWheel(static_cast<int>(static_cast<INT_PTR>(wParam)),
                                Point{static_cast<short>(LOWORD(lParam)),
                                      static_cast<short>(HIWORD(lParam))});
      // 转发时会临时把前台切给目标窗口、随后切回遮罩；激活遮罩会把它抬到置顶层最前，
      // 压住同为 TOPMOST 的预览/横幅/决策条。放在这里而不是成功分支之后：
      // 失败回退、采集区外、暂停这几种早退路径同样经历过切前台，都要补一次重新置顶。
      // 两步 Z 序变更落在同一个 UI 线程回合内，实测没有中间帧
      RaiseFloatingLayers();
      return 0;
    case kMsgQuit:
      RequestQuit();
      return 0;
    case WM_CLOSE:
      RequestQuit();
      return 0;
    case kTrayIcon:
      // 左键与右键都弹托盘菜单（用户指定：左键不再直接唤起截图）。
      // TrayService 已设 NOTIFYICON_VERSION_4：真实点击走 NIN_SELECT/NIN_KEYSELECT/WM_CONTEXTMENU，
      // 旧版 WM_LBUTTONUP/WM_RBUTTONUP 只有降级到 legacy 行为时才会来，两条路径都收
      switch (LOWORD(lParam)) {
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case NIN_SELECT:
        case NIN_KEYSELECT:
        case WM_CONTEXTMENU:
          ToggleTrayMenu();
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
  // 开机自启用 --minimized 启动：安静常驻托盘，登录时不弹冲突提示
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
      FloatBar* bar = overlayHost_.floatBar();
      if (ScrollState().active) {
        // 长截图进行中：悬浮条只作「截图后进决策态」的标识，按钮不切模式
      } else if (index == 1) {
        // 长截图：已在决策态就直接沿用选区进 P05；否则只切唤起意图，
        // 等用户框选/单击选定区域后再开始拼接（抓取中重复点不会二次 Activate）
        if (session_.state() == SessionState::Decision && !overlayHost_.selection().Empty()) {
          EnterLongShot();
        } else {
          pendingLongShot_ = true;
          if (bar != nullptr) {
            bar->SetMode(FloatBarMode::LongShot);
          }
          if (!overlayHost_.IsVisible()) {
            ActivateOverlay();
          }
        }
      } else {
        // 截图：清掉「选定后直接长截图」，高亮回到截图
        pendingLongShot_ = false;
        if (bar != nullptr) {
          bar->SetMode(FloatBarMode::Capture);
        }
        if (!overlayHost_.IsVisible()) {
          ActivateOverlay();
        }
      }
      // 点过悬浮条后焦点会落到它身上，不抢回遮罩 Esc/Enter 就失灵
      overlayHost_.FocusOverlay();
      // 抢焦点可能把遮罩提到悬浮条上面；条该显示时重新压回去（长截图/决策态下表本来隐藏）
      overlayHost_.RaiseFloatBar();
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
  settingsWindow_.SetOnHotkeyModeChanged([this](HotkeyMode mode) {
    config_.hotkeyMode = mode;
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
    // 点击遮罩会把它激活并抬到置顶层最前，把预览/决策条/横幅压到下面（看起来像自动隐藏）：
    // 按下瞬间把这些浮层重新置顶；只提 Z 序，不重算布局、不打断点击
    if (message == WM_LBUTTONDOWN) {
      RaiseFloatingLayers();
    }
    // 长截图复用决策条：目标矩形区不做任何点击/拖动语义（右键/双击退出由遮罩自己处理）
    if (overlayHost_.longShot()) {
      return;
    }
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
        ActivateOverlayForHotkey();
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
          // 用带超时的同步发送：退出流程里 UI 线程正在 join 本线程，
          // 无限等待会把"管道线程等 UI、UI 等管道线程"变成永久死锁
          DWORD_PTR dispatchResult = 0;
          if (::SendMessageTimeoutW(messageWindow_, kMsgTestCommand, 0,
                                    reinterpret_cast<LPARAM>(&context), SMTO_NORMAL,
                                    kTestCommandTimeoutMs, &dispatchResult) == 0) {
            SPDLOG_WARN("测试通道命令等 UI 线程超时 command={}", command);
            return std::string("timeout\n");
          }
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

  // 启动策略（C-79）：双击 exe / 开机自启只在托盘常驻，不自动进入截图抓取状态；
  // 需要截图时按快捷键或点托盘图标。热键被占用时仍弹原型 P08 的冲突提示，
  // 而不是静默待在托盘让用户以为程序没反应
  if (!hotkeyRegistered_ && !testMode_ && !minimizedMode) {
    SPDLOG_WARN("启动时快捷键被占用：弹出冲突提示");
    const std::vector<MonitorInfo>& monitors = overlayHost_.monitors();
    if (!monitors.empty()) {
      conflictDialog_.Show(monitors.front(), Utf8ToWide(config_.hotkey));
    }
  } else {
    // 首次启动落一份默认配置，后续启动直接按它来
    if (!configExistedAtStartup_) {
      const Result<void> saved = SaveConfigToFile(configPath_, config_);
      if (saved.IsErr()) {
        SPDLOG_WARN("首次启动写默认配置失败 错误码={}", static_cast<int>(saved.error()));
      }
    }
    SPDLOG_INFO("启动完成：常驻托盘，等待快捷键或托盘图标");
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
    const StitchStats stats = stitchWorker_.stats();
    return std::string("active=") + (ScrollState().active ? "1" : "0") +
           " frames=" + std::to_string(stats.frameCount) +
           " height=" + std::to_string(stats.totalHeight) + "\n";
  }
  if (command == "longshot-state") {
    const StitchStats stats = stitchWorker_.stats();
    std::string reply = std::string("active=") + (ScrollState().active ? "1" : "0") + "\n";
    reply += "paused=" + std::string(ScrollState().paused ? "1" : "0") + "\n";
    reply += "frames=" + std::to_string(stats.frameCount) + "\n";
    reply += "height=" + std::to_string(stats.totalHeight) + "\n";
    // 固定上下边带与滚动内容高度：E2E 用它断言「页脚不参与拼接、长图里只保留一份」
    reply += "content=" + std::to_string(stats.contentHeight) + "\n";
    reply += "bands=" + std::to_string(stats.topBand) + "," + std::to_string(stats.bottomBand) + "\n";
    reply += "offset=" + std::to_string(stats.lastOffset) + "\n";
    reply += "banner=" + xcap::ToUtf8(banner_.text()) + "\n";
    reply += "banner_kind=" + std::string(banner_.kind() == BannerKind::Warn ? "warn" : "hint") + "\n";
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
    // 跳过 100ms 去抖直接抓一帧；拼接在工作线程，命令返回前等它拼完
    // （E2E 要确定性节奏，不能靠 sleep 猜后台什么时候完成）
    CaptureLongFrame();
    stitchWorker_.WaitIdle();
    DrainFrameOutcomes();
    // 测试命令绕过了滚动停顿判定：抓完立刻恢复浮层，不影响后续断言
    RestoreLongShotFloats();
    const StitchStats stats = stitchWorker_.stats();
    return "height=" + std::to_string(stats.totalHeight) +
           " frames=" + std::to_string(stats.frameCount) +
           " offset=" + std::to_string(stats.lastOffset) + "\n";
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
    const int rows[6][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {2, 0}, {2, 1}};
    for (int i = 0; i < 6; ++i) {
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
  // 悬浮条高亮先跟着本次唤起意图走：即使遮罩已经可见（Activate 被拒），
  // 托盘/悬浮条切换的意图也要立刻反映在按钮上
  if (FloatBar* bar = overlayHost_.floatBar(); bar != nullptr) {
    bar->SetMode(pendingLongShot_ ? FloatBarMode::LongShot : FloatBarMode::Capture);
  }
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

void AppController::ActivateOverlayForHotkey() {
  // 设置页「快捷键唤起状态」：长截图时先记下意图，选好区域直接进 P05
  pendingLongShot_ = config_.hotkeyMode == HotkeyMode::LongShot;
  ActivateOverlay();
}

void AppController::RaiseFloatingLayers() {
  if (ScrollState().active) {
    RaiseTopmost(previewBar_.hwnd(), previewBar_.IsVisible());
    RaiseTopmost(banner_.hwnd(), banner_.IsVisible());
  }
  if (ScrollState().active || session_.state() == SessionState::Decision) {
    RaiseTopmost(decisionBar_.hwnd(), decisionBar_.IsVisible());
  }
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
  const ScrollSession* scroll = ScrollStateOrNull();
  if (scroll != nullptr && scroll->active) {
    return std::to_wstring(selection.w) + L" × " +
           std::to_wstring(stitchWorker_.stats().totalHeight);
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
  // 预览图与横幅各自一套渲染器（D2D 的 DC 目标不可重入），首次进入长截图时才创建
  if (!previewRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化预览图渲染器失败");
  }
  if (!previewBar_.Create(instance_, &previewRenderer_)) {
    SPDLOG_ERROR("创建长截图预览图失败");
  }
  if (!bannerRenderer_.Initialize()) {
    SPDLOG_ERROR("初始化长截图横幅渲染器失败");
  }
  if (!banner_.Create(instance_, &bannerRenderer_)) {
    SPDLOG_ERROR("创建长截图横幅失败");
  }
}

void AppController::EnterLongShot() {
  if (ScrollState().active) {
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
  const StitchStats cachedStats = stitchWorker_.stats();
  const bool reuseCache = ScrollState().cached && stitchWorker_.hasSession() && !cachedStats.broken &&
                          ScrollState().selection == selection;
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
    // 换选区重开＝旧会话作废：旧临时目录要连目录一起删，否则 %TEMP%\XCap 下会留下
    // 只剩空壳的 cap_*（分片由引擎 Reset 删，目录没人管）
    if (!stitchDir_.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(stitchDir_, ec);
      if (ec) {
        SPDLOG_WARN("清理旧长截图临时目录失败 路径={}", xcap::ToUtf8(stitchDir_.wstring()));
      }
      stitchDir_.clear();
    }
    stitchDir_ = std::filesystem::path(TempWorkDir()) /
                 ("cap_" + std::to_string(::GetTickCount64()));
    if (!stitchWorker_.Start(stitchDir_, StitchConfig{}, frame)) {
      SPDLOG_ERROR("长截图：首帧加入缓冲失败 尺寸={}x{}", frame.width, frame.height);
      ShowToast(ToastKind::Failed, L"长截图失败", L"无法建立拼接缓冲");
      return;
    }
    ScrollState().cached = true;
  } else if (!stitchWorker_.Resume()) {
    SPDLOG_ERROR("长截图：恢复拼接线程失败");
    ShowToast(ToastKind::Failed, L"长截图失败", L"无法恢复拼接线程");
    return;
  }
  // 回调在 worker 线程执行：只入队 + 通知，浮层留给 UI 线程处理
  stitchWorker_.SetResultCallback([this](const StitchFrameOutcome& outcome) {
    {
      std::lock_guard<std::mutex> lock(frameOutcomeMutex_);
      pendingFrameOutcomes_.push_back(outcome);
    }
    ::PostMessageW(messageWindow_, kMsgLongShotFrameDone, 0, 0);
  });
  ScrollState().selection = selection;
  ScrollState().active = true;
  ScrollState().paused = false;
  previewHiddenForScroll_ = false;
  decisionHiddenForScroll_ = false;
  restoreRetryLogged_ = false;
  tooLongWarned_ = false;
  lastDroppedFrames_ = 0;

  session_.Dispatch(SessionEvent::DecideLongShot);
  // 抢焦点会把遮罩提到置顶层最前：先抢焦点，再挖洞并显示悬浮条（SetLongShot 内会重新置顶）
  overlayHost_.FocusOverlay();
  overlayHost_.SetLongShot(true);
  decisionBar_.SetLongMode(true);
  // 悬浮条在长截图期间保持可见：高亮长截图档，提示它只是「进决策态」的入口
  if (FloatBar* bar = overlayHost_.floatBar(); bar != nullptr) {
    bar->SetMode(FloatBarMode::LongShot);
  }
  RefreshLongShotPreview();
  UpdateLongShotUi();
  // 引导横幅只在本次会话首次进入时出现，贴采集区内部顶部居中；滚动第一帧收起
  if (!ScrollState().bannerIntroShown) {
    ScrollState().bannerIntroShown = true;
    ShowBanner(L"滚动鼠标滚轮开始长截图", BannerKind::Hint);
  } else {
    HideBanner();
  }

  // 滚轮：钩子回调只把事件投递回 UI 线程（区内拦截、区外放行并提示），
  // 转发/注入在 HandleMessage(kMsgLongShotWheel) 里做，钩子必须立刻返回
  scrollDriver_.SetCaptureArea(selection);
  scrollDriver_.SetTargetWindow(TargetWindowAt(LongShotCenter()));
  // 真机用真实滚轮注入（兼容自绘/子控件窗口），测试模式只用 PostMessage
  scrollDriver_.SetUseInjection(!testMode_);
  scrollDriver_.SetOnWheel(
      [this](int delta, Point point, bool inside) { OnLongShotWheel(delta, point, inside); });
  scrollDriver_.SetWheelSink(messageWindow_, kMsgLongShotWheel);
  if (!scrollDriver_.Install()) {
    SPDLOG_WARN("长截图：滚轮钩子安装失败，改用测试通道/直接抓帧");
  }
  ResetScrollGate(scrollGate_);
  MarkCaptured(scrollGate_, NowMs());
  ::SetTimer(messageWindow_, kLongShotTimerId, 50, nullptr);
  SPDLOG_INFO("进入长截图 选区=({},{},{}x{}) 目标窗口=0x{:X} 续拼={}", selection.x, selection.y,
              selection.w, selection.h, reinterpret_cast<uintptr_t>(scrollDriver_.targetWindow()),
              reuseCache ? 1 : 0);
}

void AppController::ExitLongShot(bool keepCache) {
  if (!ScrollState().active && !ScrollState().cached) {
    return;
  }
  StopLongShotCapture();
  // 退出时清掉"滚动期间藏起浮层"的标记，避免下次进入误判
  previewHiddenForScroll_ = false;
  decisionHiddenForScroll_ = false;
  restoreRetryLogged_ = false;
  overlayHost_.SetLongShot(false);
  previewBar_.Hide();
  HideBanner();
  decisionBar_.SetLongMode(false);
  decisionBar_.SetLongShotFrames(0);
  if (FloatBar* bar = overlayHost_.floatBar(); bar != nullptr) {
    bar->SetMode(FloatBarMode::Capture);  // 回到决策态：高亮回到普通截图
  }
  ScrollState().active = false;
  ScrollState().paused = false;
  // CapLong/Scrolling → Decision：只切换视图，拼接数据按 keepCache 决定保留还是销毁
  session_.Dispatch(SessionEvent::SwitchToNormalShot);
  if (keepCache) {
    ScrollState().cached = stitchWorker_.hasSession();
  } else {
    stitchWorker_.Reset();
    ScrollState().cached = false;
    // 退出即销毁缓存：再进长截图从头开始，引导横幅重新出现
    ScrollState().bannerIntroShown = false;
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
  // 先不再收新帧；在途那一帧仍会拼完，结果消息到达时按 ScrollState().active 决定要不要刷 UI
  stitchWorker_.Pause();
}

void AppController::UpdateLongShotUi() {
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr || !stitchWorker_.hasSession()) {
    return;
  }
  const StitchStats stats = stitchWorker_.stats();
  const int frames = std::max(0, stats.frameCount - 1);
  const PreviewImage image = previewSnapshot_.pixels.empty()
                                 ? PreviewImage{}
                                 : PreviewImage{previewSnapshot_.pixels.data(),
                                                previewSnapshot_.width, previewSnapshot_.height};
  const float total = static_cast<float>(std::max(1, stats.totalHeight));
  const float viewportTop = static_cast<float>(stats.viewportTop) / total;
  const float viewportHeight = static_cast<float>(stats.viewportHeight) / total;
  previewBar_.Show(*anchor, overlayHost_.selection(), frames, image, decisionBar_.widthDip(),
                   decisionBar_.heightDip(), viewportTop, viewportHeight);
  decisionBar_.SetLongShotFrames(frames);
  decisionBar_.Show(*anchor, overlayHost_.selection(), CurrentSizeText());
}

void AppController::RestoreLongShotFloats() {
  if (!previewHiddenForScroll_ && !decisionHiddenForScroll_) {
    return;
  }
  if (!ScrollState().active) {
    // 退出路径自己会摆浮层，别在这里抢着显示；标记由 ExitLongShot 清，这里也顺手清掉
    previewHiddenForScroll_ = false;
    decisionHiddenForScroll_ = false;
    restoreRetryLogged_ = false;
    return;
  }
  if (overlayHost_.anchorMonitor() == nullptr || !stitchWorker_.hasSession()) {
    // 条件暂时不满足时保留标记：宁可下一拍再试，也不能把浮层永久留在隐藏态。
    // 定时器 50ms 一拍，只在首拍记一次日志，避免刷屏
    if (!restoreRetryLogged_) {
      restoreRetryLogged_ = true;
      SPDLOG_WARN("长截图：滚动停顿但暂时无法恢复浮层（锚定屏/拼接会话不可用），稍后重试");
    }
    return;
  }
  // 校验通过才取预览快照：失败重试路径每 50ms 一次，不能每次都整块拷贝缩略图
  RefreshLongShotPreview();
  previewHiddenForScroll_ = false;
  decisionHiddenForScroll_ = false;
  restoreRetryLogged_ = false;
  SPDLOG_INFO("长截图：滚动停顿，恢复抓帧期间临时隐藏的浮层");
  UpdateLongShotUi();
}

void AppController::RefreshLongShotPreview() {
  StitchPreview snapshot;
  if (stitchWorker_.FetchPreview(&snapshot)) {
    previewSnapshot_ = std::move(snapshot);
  } else {
    previewSnapshot_ = StitchPreview{};
  }
}

void AppController::ShowBanner(const std::wstring& text, BannerKind kind, int autoHideMs) {
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr) {
    return;
  }
  banner_.Show(*anchor, overlayHost_.selection(), text, kind);
  if (autoHideMs > 0) {
    ::SetTimer(messageWindow_, kBannerTimerId, static_cast<UINT>(autoHideMs), nullptr);
  } else {
    ::KillTimer(messageWindow_, kBannerTimerId);
  }
}

void AppController::HideBanner() {
  ::KillTimer(messageWindow_, kBannerTimerId);
  banner_.Hide();
}

void AppController::OnLongShotWheel(int delta, Point, bool inside) {
  if (!ScrollState().active || ScrollState().paused) {
    return;
  }
  // 钩子回调已按采集区判定过；区外只提示，不打断当前采集
  if (!inside) {
    ShowBanner(L"请在采集区内滚动", BannerKind::Hint, tok::kBannerAutoHideMs);
    return;
  }
  if (banner_.IsVisible() && banner_.text() == L"请在采集区内滚动") {
    HideBanner();
  }
  // 转发失败就别记账：目标窗口根本没动，100ms 后抓到的是同一屏，
  // 会被拼成「已到内容末尾」，把"没转过去"伪装成"已经到底"
  if (!scrollDriver_.lastForwardOk()) {
    SPDLOG_WARN("长截图：滚轮未能转发到目标窗口 窗口=0x{:X}",
                reinterpret_cast<uintptr_t>(scrollDriver_.targetWindow()));
    ShowBanner(L"无法向该窗口转发滚动，请直接在该窗口内滚动", BannerKind::Warn,
               tok::kBannerAutoHideMs);
    return;
  }
  NoteWheel(scrollGate_, delta, NowMs());
  // 方向先验：滚轮向下（delta<0）时内容应整体上移（offset>0），反之亦然。
  // 重复内容会把位移匹配到反方向、让预览视口往回跳，靠这个先验挡掉（C-77）
  stitchWorker_.SetPreferredDirection(delta < 0 ? 1 : -1);
}

void AppController::OnLongShotTimer() {
  if (!ScrollState().active || ScrollState().paused || saveDialogOpen_) {
    return;
  }
  const long long now = NowMs();
  // 滚动停顿（增量已清空且静默超过 kFloatsRestoreMs）才恢复抓帧期间藏起的浮层；
  // 不能只看 ShouldCapture==false——去抖/节流两条分支都会返回 false，但那不代表滚动结束
  if (scrollGate_.pendingDelta == 0 &&
      (scrollGate_.lastWheelMs < 0 || now - scrollGate_.lastWheelMs >= kFloatsRestoreMs)) {
    RestoreLongShotFloats();
  }
  if (!ShouldCapture(scrollGate_, now)) {
    return;
  }
  const int capturedDelta = TakeCapture(scrollGate_, now);
  lastWheelDeltaForLog_ = capturedDelta;
  // 只有「这次抓帧确实对应一次新滚轮」的无变化才算到末尾；滚轮停手后的补抓不算，
  // 否则每次停手都会误报「已到内容末尾」
  CaptureLongFrame(capturedDelta != 0);
}

void AppController::CaptureLongFrame(bool countNoChange) {
  if (!ScrollState().active || ScrollState().paused || overlayHost_.selection().Empty() ||
      !stitchWorker_.hasSession()) {
    return;
  }
  const Rect selection = overlayHost_.selection();
  // 锚定屏取不到时先别藏浮层：一旦藏了就没有人负责再显示回来
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr) {
    SPDLOG_WARN("长截图：取不到锚定屏，跳过本帧（不隐藏浮层，避免藏了不再显示）");
    return;
  }
  const bool bannerWasVisible = banner_.IsVisible();
  const std::wstring bannerText = banner_.text();
  const BannerKind bannerKind = banner_.kind();
  // 判断是否压进采集区时外扩 2px：DWM 取整与 1px 描边可能溢入，宁可多藏也不把浮层拼进长图。
  // 只藏真正重叠的浮层，不重叠的保持显示；藏起的保持到滚动停顿再恢复，避免逐帧闪烁
  const Rect probe{selection.x - 2, selection.y - 2, selection.w + 4, selection.h + 4};
  const auto overlapsSelection = [&probe](const Rect& rect) {
    return !rect.Intersect(probe).Empty();
  };
  if (!previewHiddenForScroll_ && previewBar_.IsVisible() &&
      overlapsSelection(previewBar_.physicalRect())) {
    previewBar_.Hide();
    previewHiddenForScroll_ = true;
    restoreRetryLogged_ = false;  // 新的隐藏回合：恢复失败要重新记一次日志
    SPDLOG_INFO("长截图：预览图压进采集区，滚动期间临时隐藏");
  }
  // 决策条只看卡片本身：分层窗比卡片多出上/下 36 DIP 的气泡带，那部分是全透明的，
  // 抓屏不会把透明像素拼进长图。用整窗矩形会把「卡片明明在选区下方」也判成重叠，
  // 导致每次抓帧都藏一次决策条——这正是滚动时决策条一直闪的原因
  if (!decisionHiddenForScroll_ && decisionBar_.IsVisible() &&
      overlapsSelection(decisionBar_.physicalRect())) {
    decisionBar_.Hide();
    decisionHiddenForScroll_ = true;
    restoreRetryLogged_ = false;  // 新的隐藏回合：恢复失败要重新记一次日志
    SPDLOG_INFO("长截图：决策条压进采集区，滚动期间临时隐藏");
  }
  // 横幅贴采集区顶部，抓帧时一律藏起，抓完按原状态恢复（首帧滚动后本就收起）
  banner_.Hide();
  // 隐藏是异步的：不等 DWM 合成完，BitBlt 抓到的还是上一帧（浮层还在屏幕上）
  ::DwmFlush();
  const Result<CapturedScreen> shot = captureRouter_.capture().CaptureRect(selection);
  // 抓屏结束：没被藏起的浮层本来就是可见的，这里不再重复 Show（会把决策条按帧重绘成闪烁）；
  // 被藏起的等滚动停顿再恢复。横幅只在这一帧临时藏起，抓完按原状态恢复
  if (bannerWasVisible) {
    banner_.Show(*anchor, selection, bannerText, bannerKind);
  }
  if (shot.IsErr()) {
    SPDLOG_WARN("长截图：抓帧失败 错误码={}", static_cast<int>(shot.error()));
    ShowBanner(L"抓帧失败，请再滚动一次", BannerKind::Warn, tok::kBannerAutoHideMs);
    return;
  }
  Bitmap frame;
  frame.width = shot.value().bitmap.width;
  frame.height = shot.value().bitmap.height;
  frame.pixels = shot.value().bitmap.pixels;
  DumpLongShotFrame(frame);
  if (!stitchWorker_.EnqueueFrame(std::move(frame), countNoChange)) {
    SPDLOG_WARN("长截图：拼接线程未运行，丢弃一帧");
    return;
  }
  // 队列满时工作线程会丢最旧帧，这里丢的是用户的滚动内容，必须留痕而不是静默
  const int dropped = stitchWorker_.droppedFrames();
  if (dropped > lastDroppedFrames_) {
    SPDLOG_WARN("长截图：拼接队列已满，丢弃 {} 帧（累计 {}）", dropped - lastDroppedFrames_, dropped);
    lastDroppedFrames_ = dropped;
  }
}

void AppController::DrainFrameOutcomes() {
  std::vector<StitchFrameOutcome> outcomes;
  {
    std::lock_guard<std::mutex> lock(frameOutcomeMutex_);
    outcomes.swap(pendingFrameOutcomes_);
  }
  for (const StitchFrameOutcome& outcome : outcomes) {
    OnFrameStitched(outcome);
  }
}

void AppController::OnFrameStitched(const StitchFrameOutcome& outcome) {
  // 会话已经退出（切换/取消）或已判定中断：结果只用于统计，不再动浮层
  if (!ScrollState().active || ScrollState().paused) {
    return;
  }
  const MonitorInfo* anchor = overlayHost_.anchorMonitor();
  if (anchor == nullptr) {
    return;
  }
  const Rect selection = overlayHost_.selection();
  // 滚动第一帧出现即收起引导横幅，本次会话不再重放（原型 P05 未滚动态）
  if (banner_.IsVisible() && banner_.text() == kScrollHint) {
    HideBanner();
  }
  switch (outcome.status) {
    case StitchStatus::Appended:
      // 继续滚出新内容：末尾提示消失、计数清零（由引擎自己清零）
      if (banner_.IsVisible() && banner_.text() == kEndedText) {
        HideBanner();
      }
      if (outcome.stats.totalHeight > FrameBuffer::kMaxMemoryRows && !tooLongWarned_) {
        tooLongWarned_ = true;
        ShowBanner(L"图片较大，继续拼接可能变慢", BannerKind::Warn, tok::kBannerAutoHideMs);
      }
      LogLongShotFrame("追加", outcome);
      break;
    case StitchStatus::NoChange:
      LogLongShotFrame("无变化", outcome);
      if (outcome.stats.noChangeCount >= outcome.stats.noChangeLimit) {
        ShowBanner(kEndedText, BannerKind::Warn);
      }
      break;
    case StitchStatus::Broken:
      // 宁可中断提示「已保留前 N 屏」，也不静默拼错（技术方案 §7.2）
      SPDLOG_WARN("长截图：拼接中断 最佳位移={} 分数={:.3f} 平均差={:.2f}", outcome.debugOffset,
                  outcome.debugScore, outcome.debugMeanAbsDiff);
      ShowBanner(L"滚动过快，上一屏未能拼接，已保留前 " +
                     std::to_wstring(std::max(1, outcome.stats.frameCount - 1)) + L" 屏",
                 BannerKind::Warn, tok::kBannerAutoHideMs);
      ScrollState().paused = true;
      StopLongShotCapture();
      // 抓帧已停：把滚动期间藏起的预览/决策条恢复回来，用户仍可保存/复制；
      // 恢复已包含最新一次重绘，尾部不再重复 Show
      RestoreLongShotFloats();
      return;
  }
  // 预览图按最新拼接结果变长，决策条的尺寸文字跟着累计高度走；
  // 滚动期间被临时藏起的浮层不在这里重画，等滚动停顿由 RestoreLongShotFloats 统一恢复
  RefreshLongShotPreview();
  const int frames = std::max(0, outcome.stats.frameCount - 1);
  if (!previewHiddenForScroll_) {
    const PreviewImage image =
        previewSnapshot_.pixels.empty()
            ? PreviewImage{}
            : PreviewImage{previewSnapshot_.pixels.data(), previewSnapshot_.width,
                           previewSnapshot_.height};
    const float frameTotal = static_cast<float>(std::max(1, outcome.stats.totalHeight));
    previewBar_.Show(*anchor, selection, frames, image, decisionBar_.widthDip(),
                     decisionBar_.heightDip(),
                     static_cast<float>(outcome.stats.viewportTop) / frameTotal,
                     static_cast<float>(outcome.stats.viewportHeight) / frameTotal);
  }
  if (!decisionHiddenForScroll_) {
    decisionBar_.SetLongShotFrames(frames);
    decisionBar_.Show(*anchor, selection, CurrentSizeText());
  }
}

// 诊断落盘：XCAP_LONGSHOT_DUMP=<目录> 时把每帧原样写成 BMP，日志里记索引方便与拼接结果对齐。
// 只在排查「反向滚动拼出重复段」这类问题上手动开启；正常使用完全不碰磁盘
void AppController::DumpLongShotFrame(const Bitmap& frame) {
  if (!longShotDumpInited_) {
    longShotDumpInited_ = true;
    wchar_t buffer[MAX_PATH]{};
    const DWORD length = ::GetEnvironmentVariableW(L"XCAP_LONGSHOT_DUMP", buffer, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
      longShotDumpDir_ = buffer;
    }
  }
  if (longShotDumpDir_.empty() || !frame.Valid()) {
    return;
  }
  std::error_code ec;
  std::filesystem::create_directories(longShotDumpDir_, ec);
  const int index = ++longShotDumpIndex_;
  const std::filesystem::path path =
      longShotDumpDir_ / (L"frame_" + std::to_wstring(index) + L".bmp");
  WriteDumpBmp(path, frame);
  SPDLOG_INFO("长截图：诊断落盘 #{} 尺寸={}x{} 路径={}", index, frame.width, frame.height,
              xcap::ToUtf8(path.wstring()));
}

// 单帧诊断日志：位移/匹配质量/视口位置/时间间隔都记下来，
// 用户反馈"预览视口偶发往上跳"时靠它定位是匹配错位、抓帧顺序错、还是视口记账错（C-77）
void AppController::LogLongShotFrame(const char* tag, const StitchFrameOutcome& outcome) {
  const long long now = NowMs();
  const long long sinceWheel = scrollGate_.lastWheelMs < 0 ? -1 : now - scrollGate_.lastWheelMs;
  const long long sinceCapture = lastLongShotLogMs_ < 0 ? -1 : now - lastLongShotLogMs_;
  lastLongShotLogMs_ = now;
  const double viewportRatio =
      outcome.stats.totalHeight > 0
          ? static_cast<double>(outcome.stats.viewportTop) / static_cast<double>(outcome.stats.totalHeight)
          : 0.0;
  SPDLOG_INFO(
      "长截图帧[{}] 位移={}px 分数={:.3f} 一致={:.3f} 累计={}px 视口={}px({:.3f}) 高={}px "
      "边带={}/{} 插入={} 追加={} 帧顶={} 缓冲顶={} 帧数={} 掉帧={} 滚轮增量={} 距滚轮={}ms 距上帧={}ms",
      tag, outcome.stats.lastOffset, outcome.stats.lastScore, outcome.stats.lastAgreeRatio,
      outcome.stats.totalHeight, outcome.stats.viewportTop, viewportRatio,
      outcome.stats.viewportHeight, outcome.stats.topBand, outcome.stats.bottomBand,
      outcome.stats.lastPrependRows, outcome.stats.lastAppendRows, outcome.stats.lastFrameTop,
      outcome.stats.contentTop, outcome.stats.frameCount, stitchWorker_.droppedFrames(),
      lastWheelDeltaForLog_, sinceWheel, sinceCapture);
  // 方向异常：滚轮明明在下滚（delta<0）却算出负位移，或反之——这正是"视口往上跳"的形态
  if (lastWheelDeltaForLog_ != 0 &&
      ((lastWheelDeltaForLog_ < 0 && outcome.stats.lastOffset < 0) ||
       (lastWheelDeltaForLog_ > 0 && outcome.stats.lastOffset > 0))) {
    SPDLOG_WARN("长截图：位移方向与滚轮方向相反（滚轮={} 位移={}px），请检查是否匹配到重复内容",
                lastWheelDeltaForLog_, outcome.stats.lastOffset);
  }
}

bool AppController::BuildLongShotBitmap(CapturedBitmap* out) {
  std::vector<uint32_t> pixels;
  int width = 0;
  int height = 0;
  // Materialize 内部会等队列清空 + 在途帧拼完，保证导出的是稳定画面
  if (!stitchWorker_.Materialize(&pixels, &width, &height)) {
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
      if (ScrollState().active) {
        // 长截图决策条的首键是「普通截图」：切回决策态但保留已拼帧（T2.5）
        SPDLOG_INFO("长截图切回普通截图（保留 {}px 待续拼）",
                    stitchWorker_.stats().totalHeight);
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
  if (ScrollState().active) {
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
  // 截图完成后不再弹右下角 toast（C-79）：成功本身有日志与浮层消失可依据，不打扰用户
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
  const bool longShot = ScrollState().active;
  CapturedBitmap image;
  int imageWidth = 0;
  int imageHeight = 0;
  if (longShot) {
    // 长图不在 UI 线程整幅合成：下面走流式编码，整幅进内存会把峰值内存顶到数百 MB
    const StitchStats stats = stitchWorker_.stats();
    imageWidth = stats.width;
    imageHeight = stats.totalHeight;
    if (imageWidth <= 0 || imageHeight <= 0) {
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
    imageWidth = image.width;
    imageHeight = image.height;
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
  HideBanner();
  overlayHost_.SetTemporarilyHidden(true);
  saveDialogOpen_ = true;
  const Result<SaveDialogResult> chosen = ShowSaveDialog(options);
  saveDialogOpen_ = false;
  overlayHost_.SetTemporarilyHidden(false);
  if (chosen.IsErr()) {
    if (chosen.error() == ErrorCode::SaveCanceled) {
      SPDLOG_INFO("另存为被取消，保持决策态");
      if (ScrollState().active) {
        // 对话框期间抓帧被暂停，这里按最新内容重摆；清掉"滚动期间藏起"的标记
        previewHiddenForScroll_ = false;
        decisionHiddenForScroll_ = false;
        restoreRetryLogged_ = false;
        UpdateLongShotUi();
      } else {
        ShowDecisionBar();
      }
      return;  // 用户取消：会话保持在决策态，不提示失败
    }
    SPDLOG_ERROR("保存失败：打不开另存为对话框 错误码={}", static_cast<int>(chosen.error()));
    if (ScrollState().active) {
      // 长截图中进对话框前已经藏过一次浮层：这里不复位标记，后续抓帧会因标记已置而
      // 跳过隐藏这条重新显示出来的决策条，把它直接拼进长图
      previewHiddenForScroll_ = false;
      decisionHiddenForScroll_ = false;
      restoreRetryLogged_ = false;
      UpdateLongShotUi();
    } else {
      ShowDecisionBar();
    }
    ShowToast(ToastKind::Failed, L"保存失败", L"无法打开另存为对话框");
    return;
  }
  Result<void> saved;
  if (longShot) {
    // 出对话框期间可能又拼进了内容：按当前发布快照重新取尺寸，保证与逐行读取一致
    const StitchStats stats = stitchWorker_.stats();
    imageWidth = stats.width;
    imageHeight = stats.totalHeight;
    saved = SaveScreenshotStreaming(
        imageWidth, imageHeight, chosen.value().path, chosen.value().format,
        [this](int y0, int rows, std::vector<uint32_t>* out) {
          return stitchWorker_.ReadRows(y0, rows, out);
        },
        &config_, configPath_);
  } else {
    saved = SaveScreenshot(image, chosen.value().path, chosen.value().format, &config_, configPath_);
  }
  if (saved.IsErr()) {
    SPDLOG_ERROR("保存失败：写入目标文件失败 路径={} 错误码={}", xcap::ToUtf8(chosen.value().path),
                 static_cast<int>(saved.error()));
    ShowToast(ToastKind::Failed, L"保存失败", L"目标文件写入失败");
    return;
  }
  SPDLOG_INFO("已保存 {}x{} → {}", imageWidth, imageHeight, xcap::ToUtf8(chosen.value().path));
  // 保存成功不再弹右下角 toast（C-79）：路径与尺寸已进日志，浮层收起即可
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
  state.hotkeyMode = config_.hotkeyMode;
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

void AppController::ToggleTrayMenu() {
  // 一次物理点击可能送来多条回调（NIN_SELECT + WM_CONTEXTMENU…），先去重再决定开/关：
  // 旧实现把重复回调当成两次点击，结果是「菜单弹出后立刻又被收起」＝闪一下就没了
  const unsigned long long now = ::GetTickCount64();
  const TrayClickAction action =
      DecideTrayClick(trayMenu_.IsVisible(), now, lastTrayClickMs_,
                      trayMenu_.lastFocusLossHideMs());
  lastTrayClickMs_ = now;
  switch (action) {
    case TrayClickAction::Ignore:
      SPDLOG_DEBUG("托盘图标点击：同一次点击的重复回调，忽略");
      return;
    case TrayClickAction::Hide:
      trayMenu_.Hide();
      SPDLOG_INFO("托盘图标再次点击：收起菜单");
      return;
    case TrayClickAction::Show:
      ShowTrayMenu();
      return;
  }
}

void AppController::HandleTrayCommand(TrayCommand command) {
  switch (command) {
    case TrayCommand::Screenshot:
      // 托盘「截图」是显式普通截图：即便设置了快捷键唤起长截图也按本次意图走
      pendingLongShot_ = false;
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

