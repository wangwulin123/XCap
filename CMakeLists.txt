cmake_minimum_required(VERSION 3.25)

project(XCap VERSION 1.0.0 LANGUAGES CXX)

if(NOT MSVC)
  message(FATAL_ERROR "XCap 1.0 仅支持 Windows + MSVC 构建")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 免运行库：Release /MT，Debug /MTd（见实施计划 §3.2）
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(warnings)

set(XCAP_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(XCAP_TESTS "${CMAKE_CURRENT_SOURCE_DIR}/tests")

# ---------------------------------------------------------------------------
# 三方库：3rd/<name> 每个都是本仓库的 git 子模块（见 .gitmodules），源码随子模块版本固定
# spdlog：header-only 引入，不编译它的 src/；SYSTEM 包含目录让 /external:W0 生效，
# 避免三方头里的告警打断 /WX 的测试目标
# ---------------------------------------------------------------------------
add_library(xcap_spdlog INTERFACE)
target_include_directories(xcap_spdlog SYSTEM INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/3rd/spdlog/include")
# 全级别都编译进来，运行时按日志器级别过滤：Release 用 info，Debug 用 debug
target_compile_definitions(xcap_spdlog INTERFACE
  SPDLOG_HEADER_ONLY
  SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG)

# ---------------------------------------------------------------------------
# xcap_core：纯 C++20，禁止包含任何 Windows 头（scripts/ci.ps1 会做源码检查）
# ---------------------------------------------------------------------------
file(GLOB XCAP_CORE_SOURCES CONFIGURE_DEPENDS "${XCAP_SRC}/core/*.cpp")
add_library(xcap_core STATIC ${XCAP_CORE_SOURCES})
target_include_directories(xcap_core PUBLIC "${XCAP_SRC}/core" "${XCAP_SRC}/pal")
target_link_libraries(xcap_core PRIVATE xcap_warnings_core)

# ---------------------------------------------------------------------------
# xcap_win：Win32 / Direct2D / 系统服务实现层
# ---------------------------------------------------------------------------
file(GLOB_RECURSE XCAP_WIN_SOURCES CONFIGURE_DEPENDS "${XCAP_SRC}/win/*.cpp")
add_library(xcap_win STATIC ${XCAP_WIN_SOURCES})
target_include_directories(xcap_win PUBLIC "${XCAP_SRC}/win" "${XCAP_SRC}/core" "${XCAP_SRC}/pal")
target_link_libraries(xcap_win PUBLIC xcap_core)
# 日志：spdlog（header-only，见 3rd/spdlog）
target_link_libraries(xcap_win PUBLIC xcap_spdlog)
target_link_libraries(xcap_win PUBLIC
  d2d1 dwrite d3d11 dxgi shlwapi shell32 ole32 windowscodecs uxtheme dwmapi user32 gdi32 advapi32
  shcore msimg32)
target_link_libraries(xcap_win PRIVATE xcap_warnings_win)

# ---------------------------------------------------------------------------
# XCap.exe
# ---------------------------------------------------------------------------
add_executable(XCap WIN32 "${XCAP_SRC}/win/app/main.cpp")
target_link_libraries(XCap PRIVATE xcap_win)
target_link_libraries(XCap PRIVATE xcap_warnings_win)

include(resources)

# ---------------------------------------------------------------------------
# 单元测试（ctest）
# ---------------------------------------------------------------------------
file(GLOB XCAP_CORE_TEST_SOURCES CONFIGURE_DEPENDS "${XCAP_TESTS}/core_tests/*.cpp")
add_executable(xcap_core_tests ${XCAP_CORE_TEST_SOURCES})
target_include_directories(xcap_core_tests PRIVATE "${XCAP_TESTS}" "${XCAP_SRC}/win")
# 组件层测试（剪贴板/配置存储/自启等 win 服务）与纯函数测试同二进制，便于注入假实现
target_link_libraries(xcap_core_tests PRIVATE xcap_win)
target_link_libraries(xcap_core_tests PRIVATE xcap_warnings_core)

enable_testing()
add_test(NAME core_tests COMMAND xcap_core_tests)

# ---------------------------------------------------------------------------
# E2E（需交互桌面，默认不进 ctest，由 scripts/e2e.ps1 显式运行）
# ---------------------------------------------------------------------------
set(XCAP_E2E_ENABLED ON CACHE BOOL "构建 E2E 驱动")
if(XCAP_E2E_ENABLED)
  file(GLOB_RECURSE XCAP_E2E_SOURCES CONFIGURE_DEPENDS "${XCAP_TESTS}/e2e/*.cpp")
  if(XCAP_E2E_SOURCES)
    add_executable(xcap_e2e ${XCAP_E2E_SOURCES})
    target_include_directories(xcap_e2e PRIVATE "${XCAP_TESTS}" "${XCAP_SRC}/win")
    target_link_libraries(xcap_e2e PRIVATE xcap_win)
    # 内存稳定性场景要读工作集（GetProcessMemoryInfo）
    target_link_libraries(xcap_e2e PRIVATE psapi)
    target_link_libraries(xcap_e2e PRIVATE xcap_warnings_win)
  endif()
endif()
