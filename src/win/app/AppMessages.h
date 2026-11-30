// 应用内部消息与窗口标识：E2E 与组件测试通过这些常量定位窗口/发消息
#pragma once

#include <windows.h>

namespace xcap {

// 隐藏的消息窗口（承载热键、托盘、唤醒通知）
inline constexpr const wchar_t* kMessageWindowClass = L"XCap.MessageWindow";
inline constexpr const wchar_t* kAppWindowTitle = L"XCap";

// 自定义消息
inline constexpr UINT kMsgWake = WM_APP + 1;       // 再次启动时唤醒
inline constexpr UINT kMsgQuit = WM_APP + 2;       // 请求退出
inline constexpr UINT kMsgCommand = WM_APP + 4;    // 命令分发（wParam: CommandId）
inline constexpr UINT kMsgStartCapture = WM_APP + 5;
inline constexpr UINT kMsgStopCapture = WM_APP + 6;
// 测试通道命令：管道服务线程 SendMessage 到 UI 线程执行（热键/窗口操作必须在 UI 线程）
inline constexpr UINT kMsgTestCommand = WM_APP + 7;

// 托盘图标 ID 与图标事件消息
inline constexpr UINT kTrayIconId = 1;
inline constexpr UINT kTrayIcon = WM_APP + 3;

}  // namespace xcap
