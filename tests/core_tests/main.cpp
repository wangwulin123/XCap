#include "TestRunner.h"

#include <windows.h>

int main(int argc, char** argv) {
  // 与产品清单保持一致：测试进程也必须是 PerMonitorV2，
  // 否则 150% 缩放下枚举到的显示器/窗口坐标会被系统虚拟化，几何断言失真。
  ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  return xcaptest::Main(argc, argv);
}
