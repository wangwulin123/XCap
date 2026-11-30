#include "ui/Icons.h"

#include <d2d1helper.h>

namespace xcap {
namespace {

// 24 网格下的钢笔：坐标全部按原型的 SVG 原值写，绘制时再统一缩放到物理像素。
// 只支持 Move/Line/Bezier 与顺时针 1/4 圆弧——原型图标只用这几种。
class Pen {
 public:
  explicit Pen(ID2D1GeometrySink* sink) : sink_(sink) {}

  void Begin(float x, float y) {
    sink_->BeginFigure(D2D1::Point2F(x, y), D2D1_FIGURE_BEGIN_HOLLOW);
    x_ = x;
    y_ = y;
  }

  void LineTo(float x, float y) {
    sink_->AddLine(D2D1::Point2F(x, y));
    x_ = x;
    y_ = y;
  }

  void CubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y) {
    sink_->AddBezier(
        D2D1::BezierSegment(D2D1::Point2F(c1x, c1y), D2D1::Point2F(c2x, c2y), D2D1::Point2F(x, y)));
    x_ = x;
    y_ = y;
  }

  // 顺时针圆弧（SVG sweep=1，y 轴向下）到 (endX, endY)，圆心与半径给定。
  // 控制点取圆周切线方向的 k=0.5522848·半径：18/24px 下与真圆弧无可辨差异。
  void ArcTo(float centerX, float centerY, float radius, float endX, float endY) {
    const float k = 0.5522848f * radius;
    const float startUnitX = (x_ - centerX) / radius;
    const float startUnitY = (y_ - centerY) / radius;
    const float endUnitX = (endX - centerX) / radius;
    const float endUnitY = (endY - centerY) / radius;
    CubicTo(x_ - startUnitY * k, y_ + startUnitX * k, endX + endUnitY * k, endY - endUnitX * k, endX,
            endY);
  }

  // 圆角矩形（原型 `.db-btn` 之外的 LongShot 竖幅即 rx=2 的圆角矩形）
  void RoundedRect(float x, float y, float w, float h, float r) {
    const float right = x + w;
    const float bottom = y + h;
    Begin(x + r, y);
    LineTo(right - r, y);
    ArcTo(right - r, y + r, r, right, y + r);
    LineTo(right, bottom - r);
    ArcTo(right - r, bottom - r, r, right - r, bottom);
    LineTo(x + r, bottom);
    ArcTo(x + r, bottom - r, r, x, bottom - r);
    LineTo(x, y + r);
    ArcTo(x + r, y + r, r, x + r, y);
  }

  void End() { sink_->EndFigure(D2D1_FIGURE_END_OPEN); }

 private:
  ID2D1GeometrySink* sink_ = nullptr;
  float x_ = 0.f;
  float y_ = 0.f;
};

// 取景框：四段「短线 + 圆角 + 短线」，对应原型 M4 8.6V6a2 2…
void BuildCapture(Pen& pen) {
  pen.Begin(4.f, 8.6f);
  pen.LineTo(4.f, 6.f);
  pen.ArcTo(6.f, 6.f, 2.f, 6.f, 4.f);
  pen.LineTo(8.6f, 4.f);
  pen.End();

  pen.Begin(15.4f, 4.f);
  pen.LineTo(18.f, 4.f);
  pen.ArcTo(18.f, 6.f, 2.f, 20.f, 6.f);
  pen.LineTo(20.f, 8.6f);
  pen.End();

  pen.Begin(20.f, 15.4f);
  pen.LineTo(20.f, 18.f);
  pen.ArcTo(18.f, 18.f, 2.f, 18.f, 20.f);
  pen.LineTo(15.4f, 20.f);
  pen.End();

  pen.Begin(8.6f, 20.f);
  pen.LineTo(6.f, 20.f);
  pen.ArcTo(6.f, 18.f, 2.f, 4.f, 18.f);
  pen.LineTo(4.f, 15.4f);
  pen.End();
}

// 竖幅 + 下箭头：原型 rect x=7 y=3 w=10 h=18 rx=2 与 M12 8.5v5.5 / M9.6 11.6 12 14 14.4 11.6
void BuildLongShot(Pen& pen) {
  pen.RoundedRect(7.f, 3.f, 10.f, 18.f, 2.f);
  pen.End();

  pen.Begin(12.f, 8.5f);
  pen.LineTo(12.f, 14.f);
  pen.End();

  pen.Begin(9.6f, 11.6f);
  pen.LineTo(12.f, 14.f);
  pen.LineTo(14.4f, 11.6f);
  pen.End();
}

// 下载箭头入托盘：原型 M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4 / M7 10l5 5 5-5 / M12 15V3
void BuildSave(Pen& pen) {
  pen.Begin(21.f, 15.f);
  pen.LineTo(21.f, 19.f);
  pen.ArcTo(19.f, 19.f, 2.f, 19.f, 21.f);
  pen.LineTo(5.f, 21.f);
  pen.ArcTo(5.f, 19.f, 2.f, 3.f, 19.f);
  pen.LineTo(3.f, 15.f);
  pen.End();

  pen.Begin(7.f, 10.f);
  pen.LineTo(12.f, 15.f);
  pen.LineTo(17.f, 10.f);
  pen.End();

  pen.Begin(12.f, 15.f);
  pen.LineTo(12.f, 3.f);
  pen.End();
}

// ×：原型 M18 6 6 18 / M6 6 18 18
void BuildCancel(Pen& pen) {
  pen.Begin(18.f, 6.f);
  pen.LineTo(6.f, 18.f);
  pen.End();

  pen.Begin(6.f, 6.f);
  pen.LineTo(18.f, 18.f);
  pen.End();
}

// ✓：原型 M20 6 9 17 4 12
void BuildConfirm(Pen& pen) {
  pen.Begin(20.f, 6.f);
  pen.LineTo(9.f, 17.f);
  pen.LineTo(4.f, 12.f);
  pen.End();
}

struct IconShape {
  void (*build)(Pen&);
  float strokeWidth;  // 24 网格下的描边宽度（原型 stroke-width）
};

// 顺序与 IconId 一一对应（Unknown 占位，无路径）
constexpr IconShape kShapes[kIconCount + 1] = {
    {nullptr, 0.f},          // Unknown
    {&BuildCapture, 1.75f},  // Capture
    {&BuildLongShot, 1.75f}, // LongShot
    {&BuildSave, 1.75f},     // Save
    {&BuildCancel, 1.9f},    // Cancel
    {&BuildConfirm, 2.2f},   // Confirm
    {&BuildCapture, 1.75f},  // ToNormal：与截图同一个取景框
};

constexpr const wchar_t* kNames[kIconCount + 1] = {L"unknown", L"capture",  L"longshot", L"save",
                                                   L"cancel",  L"confirm", L"to-normal"};

int IndexOf(IconId id) {
  const int index = static_cast<int>(id);
  return index >= 0 && index <= kIconCount ? index : 0;
}

}  // namespace

IconId IconIdAt(int index) {
  // 枚举里 Unknown 占 0，所以第 index 个合法图标是 index+1
  if (index < 0 || index >= kIconCount) {
    return IconId::Unknown;
  }
  return static_cast<IconId>(index + 1);
}

IconId IconFromName(const std::wstring& name) {
  for (int i = 1; i <= kIconCount; ++i) {
    if (name == kNames[i]) {
      return static_cast<IconId>(i);
    }
  }
  return IconId::Unknown;
}

const wchar_t* IconName(IconId id) { return kNames[IndexOf(id)]; }

bool DrawIcon(D2DRenderer& renderer, IconId id, float x, float y, float sizePx, tok::Color color) {
  const IconShape& shape = kShapes[IndexOf(id)];
  ID2D1Factory* factory = renderer.factory();
  if (shape.build == nullptr || factory == nullptr || sizePx <= 0.f) {
    return false;
  }

  // 1) 24 网格路径
  ID2D1PathGeometry* path = nullptr;
  ID2D1GeometrySink* sink = nullptr;
  bool ok = SUCCEEDED(factory->CreatePathGeometry(&path)) && path != nullptr &&
            SUCCEEDED(path->Open(&sink)) && sink != nullptr;
  if (ok) {
    Pen pen(sink);
    shape.build(pen);
    sink->Close();
  }
  if (sink != nullptr) {
    sink->Release();
    sink = nullptr;
  }

  // 2) 描边 Widen 成填充几何（DC 渲染目标不落描边像素，见文件头）
  ID2D1StrokeStyle* strokeStyle = nullptr;
  if (ok) {
    D2D1_STROKE_STYLE_PROPERTIES properties{};
    properties.startCap = D2D1_CAP_STYLE_ROUND;
    properties.endCap = D2D1_CAP_STYLE_ROUND;
    properties.dashCap = D2D1_CAP_STYLE_ROUND;
    properties.lineJoin = D2D1_LINE_JOIN_ROUND;
    properties.miterLimit = 1.f;
    properties.dashStyle = D2D1_DASH_STYLE_SOLID;
    ok = SUCCEEDED(factory->CreateStrokeStyle(properties, nullptr, 0, &strokeStyle)) &&
         strokeStyle != nullptr;
  }

  ID2D1PathGeometry* widened = nullptr;
  ID2D1GeometrySink* widenedSink = nullptr;
  if (ok) {
    ok = SUCCEEDED(factory->CreatePathGeometry(&widened)) && widened != nullptr &&
         SUCCEEDED(widened->Open(&widenedSink)) && widenedSink != nullptr;
  }
  if (ok) {
    ok = SUCCEEDED(path->Widen(shape.strokeWidth, strokeStyle, nullptr, widenedSink));
    widenedSink->Close();
  }
  if (widenedSink != nullptr) {
    widenedSink->Release();
    widenedSink = nullptr;
  }
  if (path != nullptr) {
    path->Release();
    path = nullptr;
  }
  if (strokeStyle != nullptr) {
    strokeStyle->Release();
    strokeStyle = nullptr;
  }

  // 3) 24 网格 → 物理像素：等比缩放再平移
  ID2D1TransformedGeometry* placed = nullptr;
  if (ok) {
    const float scale = sizePx / 24.f;
    const D2D1_MATRIX_3X2_F transform =
        D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(x, y);
    ok = SUCCEEDED(factory->CreateTransformedGeometry(widened, transform, &placed)) &&
         placed != nullptr;
  }
  if (widened != nullptr) {
    widened->Release();
    widened = nullptr;
  }

  if (ok) {
    renderer.FillGeometry(placed, color);
    placed->Release();
    return true;
  }
  if (placed != nullptr) {
    placed->Release();
  }
  return false;
}

}  // namespace xcap
