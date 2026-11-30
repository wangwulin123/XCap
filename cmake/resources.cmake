# 资源：清单（PerMonitorV2 / longPathAware / gdiScaling=false）+ 图标 + 版本信息
# 清单由 version.rc 独占（RT_MANIFEST），因此关闭链接器默认清单，避免重复清单报错。

set(XCAP_RES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/res")

enable_language(RC)

target_sources(XCap PRIVATE "${XCAP_RES_DIR}/version.rc")
target_include_directories(XCap PRIVATE "${XCAP_RES_DIR}")
target_link_options(XCap PRIVATE "/MANIFEST:NO")

set_source_files_properties("${XCAP_RES_DIR}/version.rc" PROPERTIES
  COMPILE_FLAGS "/nologo /c65001")
