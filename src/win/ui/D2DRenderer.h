// Direct2D 绘制器：把浮层内容画进 32 位 DIB，再由分层窗一次提交（实施计划 D1）
// 只提供浮层需要的少数原语：圆角矩形填充/描边、文字、分隔线。
#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <string>

#include "DesignTokens.h"

namespace xcap {

class D2DRenderer {
 public:
  D2DRenderer() = default;
  ~D2DRenderer();

  D2DRenderer(const D2DRenderer&) = delete;
  D2DRenderer& operator=(const D2DRenderer&) = delete;

  // alphaMode：浮层用 PREMULTIPLIED（分层窗），直接画到不透明快照上用 IGNORE
  bool Initialize(D2D1_ALPHA_MODE alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED);

  // 开始一帧：targetDc 必须是 32 位自上而下 DIB 的内存 DC
  bool BeginFrame(HDC targetDc, int width, int height);
  void EndFrame();

  void FillRoundRect(float x, float y, float w, float h, float radius, tok::Color color);
  void StrokeRoundRect(float x, float y, float w, float h, float radius, tok::Color color,
                       float strokeWidth);
  void FillRect(float x, float y, float w, float h, tok::Color color);
  // 填充任意几何：图标这类复杂轮廓先由调用方 Widen 成填充几何再交进来
  // （DC 渲染目标上 D2D 的描边原语不落像素，见 StrokeRoundRect 注释）
  void FillGeometry(ID2D1Geometry* geometry, tok::Color color);
  // align: 0 = 左, 1 = 居中, 2 = 右
  void DrawText(const std::wstring& text, float x, float y, float w, float h, float fontSize,
                tok::Color color, int align);

  // 实测文本宽度（DIP），用于"尺寸全部实测"的浮层布局
  float MeasureText(const std::wstring& text, float fontSize) const;

  ID2D1Factory* factory() const { return factory_; }
  IDWriteFactory* writeFactory() const { return writeFactory_; }

 private:
  D2D1_COLOR_F ToD2DColor(tok::Color color) const;

  ID2D1Factory* factory_ = nullptr;
  IDWriteFactory* writeFactory_ = nullptr;
  ID2D1DCRenderTarget* renderTarget_ = nullptr;
  ID2D1SolidColorBrush* brush_ = nullptr;
  bool initialized_ = false;
};

}  // namespace xcap
