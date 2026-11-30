#include "TrayService.h"

#include <shellapi.h>

#include "app/ResourceIds.h"
#include "infra/Log.h"

namespace xcap {
namespace {

NOTIFYICONDATAW MakeIconData(HWND owner, UINT iconId, UINT callbackMessage) {
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = owner;
  data.uID = iconId;
  data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  data.uCallbackMessage = callbackMessage;
  return data;
}

}  // namespace

TrayService::~TrayService() { Destroy(); }

UINT TrayService::TaskbarCreatedMessage() {
  static const UINT message = ::RegisterWindowMessageW(L"TaskbarCreated");
  return message;
}

HICON LoadAppIcon() {
  HICON icon = static_cast<HICON>(::LoadImageW(::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_XCAP),
                                               IMAGE_ICON, ::GetSystemMetrics(SM_CXSMICON),
                                               ::GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
  if (icon == nullptr) {
    // 资源 ID 与 res/version.rc 不一致时只会走到这里：不回退就完全没有图标，
    // 回退至少给个能点的图标，同时在日志里留下线索（验收反馈"图标没换"即此因）
    SPDLOG_WARN("加载应用图标失败（资源 ID {} 不存在？退回系统默认图标）", IDI_XCAP);
    icon = ::LoadIconW(nullptr, IDI_APPLICATION);
  }
  return icon;
}

bool TrayService::AddIcon() {
  if (owner_ == nullptr) {
    return false;
  }
  if (icon_ == nullptr) {
    icon_ = LoadAppIcon();
  }
  NOTIFYICONDATAW data = MakeIconData(owner_, iconId_, callbackMessage_);
  data.hIcon = icon_;
  wcsncpy_s(data.szTip, tooltip_.c_str(), _TRUNCATE);

  if (!::Shell_NotifyIconW(NIM_ADD, &data)) {
    SPDLOG_ERROR("添加托盘图标失败 error={}", ::GetLastError());
    created_ = false;
    return false;
  }
  // 使用现代通知行为（悬停提示、鼠标消息语义）
  data.uVersion = NOTIFYICON_VERSION_4;
  if (!::Shell_NotifyIconW(NIM_SETVERSION, &data)) {
    // 只是退回旧版气泡行为，不影响图标本身
    SPDLOG_WARN("设置托盘图标版本失败 error={}", ::GetLastError());
  }
  created_ = true;
  return true;
}

bool TrayService::Create(HWND owner, UINT callbackMessage, UINT iconId) {
  owner_ = owner;
  callbackMessage_ = callbackMessage;
  iconId_ = iconId;
  if (created_) {
    // 幂等：已存在时只更新提示，避免重复图标
    SetTooltip(tooltip_);
    return true;
  }
  return AddIcon();
}

void TrayService::Destroy() {
  if (created_ && owner_ != nullptr) {
    NOTIFYICONDATAW data = MakeIconData(owner_, iconId_, callbackMessage_);
    ::Shell_NotifyIconW(NIM_DELETE, &data);
  }
  created_ = false;
  if (icon_ != nullptr) {
    ::DestroyIcon(icon_);
    icon_ = nullptr;
  }
}

void TrayService::SetTooltip(const std::wstring& text) {
  tooltip_ = text;
  if (!created_ || owner_ == nullptr) {
    return;
  }
  NOTIFYICONDATAW data = MakeIconData(owner_, iconId_, callbackMessage_);
  wcsncpy_s(data.szTip, tooltip_.c_str(), _TRUNCATE);
  ::Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayService::RestoreAfterExplorerRestart() {
  if (owner_ == nullptr) {
    return;
  }
  if (created_) {
    NOTIFYICONDATAW data = MakeIconData(owner_, iconId_, callbackMessage_);
    ::Shell_NotifyIconW(NIM_DELETE, &data);
    created_ = false;
  }
  AddIcon();
}

}  // namespace xcap
