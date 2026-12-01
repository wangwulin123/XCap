#include "ui/D2DRenderer.h"

#include <d2d1helper.h>

#include "infra/Log.h"

namespace xcap {
namespace {

constexpr const wchar_t* kFontFamily = L"Segoe UI";
constexpr const wchar_t* kMonoFamily = L"Cascadia Mono";

}  // namespace

D2DRenderer::~D2DRenderer() {
  if (brush_ != nullptr) {
    brush_->Release();
    brush_ = nullptr;
  }
  if (renderTarget_ != nullptr) {
    renderTarget_->Release();
    renderTarget_ = nullptr;
  }
  if (writeFactory_ != nullptr) {
    writeFactory_->Release();
    writeFactory_ = nullptr;
  }
  if (factory_ != nullptr) {
    factory_->Release();
    factory_ = nullptr;
  }
}

D2D1_COLOR_F D2DRenderer::ToD2DColor(tok::Color color) const {
  return D2D1::ColorF(color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f);
}

bool D2DRenderer::Initialize(D2D1_ALPHA_MODE alphaMode) {
  if (initialized_) {
    return true;
  }
  const HRESULT factoryResult = ::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory_);
  if (FAILED(factoryResult)) {
    SPDLOG_ERROR("创建 D2D 工厂失败 hr=0x{:08X}", static_cast<unsigned>(factoryResult));
    return false;
  }
  const HRESULT writeResult =
      ::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(&writeFactory_));
  if (FAILED(writeResult)) {
    SPDLOG_ERROR("创建 DirectWrite 工厂失败 hr=0x{:08X}", static_cast<unsigned>(writeResult));
    return false;
  }

  D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, alphaMode), 0.f, 0.f, D2D1_RENDER_TARGET_USAGE_NONE,
      D2D1_FEATURE_LEVEL_DEFAULT);
  const HRESULT targetResult = factory_->CreateDCRenderTarget(&properties, &renderTarget_);
  if (FAILED(targetResult)) {
    SPDLOG_ERROR("创建 D2D DC 渲染目标失败 hr=0x{:08X}", static_cast<unsigned>(targetResult));
    return false;
  }
  const HRESULT brushResult =
      renderTarget_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), &brush_);
  if (FAILED(brushResult)) {
    SPDLOG_ERROR("创建 D2D 画刷失败 hr=0x{:08X}", static_cast<unsigned>(brushResult));
    return false;
  }
  initialized_ = true;
  return true;
}

bool D2DRenderer::BeginFrame(HDC targetDc, int width, int height) {
  if (!initialized_ || targetDc == nullptr || width <= 0 || height <= 0) {
    return false;
  }
  const RECT bounds{0, 0, width, height};
  if (FAILED(renderTarget_->BindDC(targetDc, &bounds))) {
    return false;
  }
  renderTarget_->BeginDraw();
  renderTarget_->SetTransform(D2D1::Matrix3x2F::Identity());
  return true;
}

void D2DRenderer::EndFrame() {
  if (!initialized_ || renderTarget_ == nullptr) {
    return;
  }
  // EndDraw 的返回值不能丢：失败时这一帧不会落到 DIB 上，表现出来就是浮层"没画出来"，
  // 不留日志的话只能靠猜（DC 目标没有设备丢失重建需求，失败即本帧作废）
  const HRESULT hr = renderTarget_->EndDraw();
  if (FAILED(hr)) {
    SPDLOG_ERROR("D2D 结束绘制失败 hr=0x{:08X}，本帧内容可能缺失", static_cast<unsigned>(hr));
  }
  // 目标是被 GDI 也写过的 DIB：刷新 GDI 批处理，保证随后 BitBlt/GetPixel 读到本次绘制
  ::GdiFlush();
}

void D2DRenderer::FillRoundRect(float x, float y, float w, float h, float radius, tok::Color color) {
  if (!initialized_ || brush_ == nullptr) {
    return;
  }
  brush_->SetColor(ToD2DColor(color));
  const D2D1_ROUNDED_RECT rect{D2D1::RectF(x, y, x + w, y + h), radius, radius};
  renderTarget_->FillRoundedRectangle(rect, brush_);
}

void D2DRenderer::StrokeRoundRect(float x, float y, float w, float h, float radius, tok::Color color,
                                  float strokeWidth) {
  // DC 渲染目标上 D2D 的描边原语（DrawRectangle/DrawRoundedRectangle）实测不落像素，
  // 这里改用四条实心矩形拼一条环：边框/光晕都只需要边框可见，直角与圆角的差异在
  // 1px 描边上不可见；浮层的圆角由 FillRoundRect 负责。
  (void)radius;
  if (!initialized_ || brush_ == nullptr || strokeWidth <= 0.f) {
    return;
  }
  const float half = strokeWidth / 2.f;
  FillRect(x - half, y - half, w + strokeWidth, strokeWidth, color);
  FillRect(x - half, y + h - half, w + strokeWidth, strokeWidth, color);
  FillRect(x - half, y + half, strokeWidth, h - strokeWidth, color);
  FillRect(x + w - half, y + half, strokeWidth, h - strokeWidth, color);
}

void D2DRenderer::FillRect(float x, float y, float w, float h, tok::Color color) {
  if (!initialized_ || brush_ == nullptr) {
    return;
  }
  brush_->SetColor(ToD2DColor(color));
  renderTarget_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush_);
}

void D2DRenderer::FillGeometry(ID2D1Geometry* geometry, tok::Color color) {
  if (!initialized_ || brush_ == nullptr || geometry == nullptr) {
    return;
  }
  brush_->SetColor(ToD2DColor(color));
  renderTarget_->FillGeometry(geometry, brush_);
}

void D2DRenderer::DrawText(const std::wstring& text, float x, float y, float w, float h, float fontSize,
                           tok::Color color, int align) {
  if (!initialized_ || writeFactory_ == nullptr || text.empty()) {
    return;
  }

  IDWriteTextFormat* format = nullptr;
  if (FAILED(writeFactory_->CreateTextFormat(kFontFamily, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                             fontSize, L"zh-CN", &format))) {
    return;
  }
  if (align == 1) {
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
  } else if (align == 2) {
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
  } else {
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
  }
  format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

  brush_->SetColor(ToD2DColor(color));
  const float oldOpacity = 1.f;
  (void)oldOpacity;
  renderTarget_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), format,
                           D2D1::RectF(x, y, x + w, y + h), brush_);
  format->Release();
}

float D2DRenderer::MeasureText(const std::wstring& text, float fontSize) const {
  if (writeFactory_ == nullptr || text.empty()) {
    return 0.f;
  }
  IDWriteTextFormat* format = nullptr;
  if (FAILED(writeFactory_->CreateTextFormat(kFontFamily, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                             fontSize, L"zh-CN", &format))) {
    return 0.f;
  }
  IDWriteTextLayout* layout = nullptr;
  float width = 0.f;
  if (SUCCEEDED(writeFactory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                                format, 4096.f, 4096.f, &layout))) {
    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(layout->GetMetrics(&metrics))) {
      width = metrics.widthIncludingTrailingWhitespace;
    }
    layout->Release();
  }
  format->Release();
  return width;
}

}  // namespace xcap
