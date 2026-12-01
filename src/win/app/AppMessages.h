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
// 拼接工作线程处理完一帧：只通知，不在消息里带指针（结果放在控制器自己的队列里）
inline constexpr UINT kMsgLongShotFrameDone = WM_APP + 8;
// 滚轮钩子回调投递到 UI 线程（wParam: delta，lParam: 屏幕坐标）：
// 钩子里只允许 PostMessage，转发/注入一律在 UI 线程做，否则消息循环会被 SendInput 卡死
inline constexpr UINT kMsgLongShotWheel = WM_APP + 9;

// 托盘图标 ID 与图标事件消息
inline constexpr UINT kTrayIconId = 1;
inline constexpr UINT kTrayIcon = WM_APP + 3;

}  // namespace xcap
