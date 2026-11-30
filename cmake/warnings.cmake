# 编译告警策略（实施计划 §3.2）
# core 与 tests：/W4 /WX（严格，任何告警即失败）
# win：/W4，不 /WX（避免 Windows SDK 头告警阻塞交付）

add_library(xcap_warnings_core INTERFACE)
target_compile_options(xcap_warnings_core INTERFACE
  /W4 /WX /permissive- /Zc:__cplusplus /utf-8 /EHsc)

add_library(xcap_warnings_win INTERFACE)
target_compile_options(xcap_warnings_win INTERFACE
  /W4 /permissive- /Zc:__cplusplus /utf-8 /EHsc)

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

if(CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_CONFIGURATION_TYPES)
  target_compile_options(xcap_warnings_core INTERFACE $<$<CONFIG:Debug>:/Od>)
endif()
