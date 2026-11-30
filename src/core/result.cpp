#include "result.h"

namespace xcap {

const char* ErrorMessage(ErrorCode code) {
  switch (code) {
    case ErrorCode::None:
      return "成功";
    case ErrorCode::ClipboardBusy:
      return "剪贴板正被其它程序占用";
    case ErrorCode::ClipboardWriteFailed:
      return "写入剪贴板失败";
    case ErrorCode::ClipboardUnsupported:
      return "剪贴板不支持该图片格式";
    case ErrorCode::SaveFailed:
      return "保存文件失败";
    case ErrorCode::SavePathInvalid:
      return "保存路径无效";
    case ErrorCode::SaveCanceled:
      return "已取消保存";
    case ErrorCode::CaptureFailed:
      return "抓取屏幕失败";
    case ErrorCode::CaptureEmptySelection:
      return "选区为空";
    case ErrorCode::CaptureComposeFailed:
      return "合成截图失败";
    case ErrorCode::ConfigReadFailed:
      return "读取配置失败，已使用默认设置";
    case ErrorCode::ConfigWriteFailed:
      return "保存配置失败";
    case ErrorCode::ConfigInvalid:
      return "配置内容无效，已使用默认设置";
    case ErrorCode::HotkeyConflict:
      return "快捷键已被其它程序占用";
    case ErrorCode::HotkeyRegisterFailed:
      return "注册快捷键失败";
    case ErrorCode::HotkeyInvalid:
      return "快捷键组合不合法";
    case ErrorCode::AutoStartWriteFailed:
      return "写入开机自启失败";
    case ErrorCode::AutoStartReadFailed:
      return "读取开机自启状态失败";
    case ErrorCode::NotSupported:
      return "当前环境不支持该操作";
    case ErrorCode::Canceled:
      return "操作已取消";
    case ErrorCode::Unknown:
      break;
  }
  return "未知错误";
}

}  // namespace xcap
