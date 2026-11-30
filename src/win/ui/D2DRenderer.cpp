#include "ui/D2DRenderer.h"

#include <d2d1helper.h>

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

bool D2DRenderer::Initialize() {
  if (initialized_) {
    return true;
  }
  if (FAILED(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory_))) {
    return false;
  }
  if (FAILED(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&writeFactory_)))) {
    return false;
  }

  D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 0.f, 0.f,
      D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);
  if (FAILED(factory_->CreateDCRenderTarget(&properties, &renderTarget_))) {
    return false;
  }
  if (FAILED(renderTarget_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), &brush_))) {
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
  renderTarget_->EndDraw();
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
  if (!initialized_ || brush_ == nullptr) {
    return;
  }
  brush_->SetColor(ToD2DColor(color));
  const D2D1_ROUNDED_RECT rect{D2D1::RectF(x + strokeWidth / 2.f, y + strokeWidth / 2.f,
                                           x + w - strokeWidth / 2.f, y + h - strokeWidth / 2.f),
                               radius, radius};
  renderTarget_->DrawRoundedRectangle(rect, brush_, strokeWidth);
}

void D2DRenderer::FillRect(float x, float y, float w, float h, tok::Color color) {
  if (!initialized_ || brush_ == nullptr) {
    return;
  }
  brush_->SetColor(ToD2DColor(color));
  renderTarget_->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush_);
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
