#include "output/ImageCodecWic.h"

#include <windows.h>
#include <oleauto.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstring>

#include "output/ClipboardService.h"

using Microsoft::WRL::ComPtr;

namespace xcap {
namespace {

constexpr const wchar_t* kPngClipboardFormatName = L"PNG";

// RAII：声明在函数最前面，保证比所有 COM 智能指针更晚销毁，
// 避免"COM 对象还活着就 CoUninitialize"导致访问冲突。
class ComScope {
 public:
  ComScope() {
    const HRESULT result = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    initialized_ = SUCCEEDED(result) || result == S_FALSE;
  }
  ~ComScope() {
    if (initialized_) {
      ::CoUninitialize();
    }
  }
  ComScope(const ComScope&) = delete;
  ComScope& operator=(const ComScope&) = delete;

 private:
  bool initialized_ = false;
};

// 把编码器写进内存流的字节拷出来（PNG/JPEG 共用）
bool ReadStreamBytes(IStream* stream, std::vector<uint8_t>* out) {
  HGLOBAL global = nullptr;
  if (stream == nullptr || FAILED(::GetHGlobalFromStream(stream, &global)) || global == nullptr) {
    return false;
  }
  const SIZE_T size = ::GlobalSize(global);
  const void* data = ::GlobalLock(global);
  if (data == nullptr) {
    return false;
  }
  // GlobalLock 成功后每条退出路径都要解锁：size 为 0 也是正常返回值，不是提前退出
  if (size == 0) {
    ::GlobalUnlock(global);
    return false;
  }
  out->assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
  ::GlobalUnlock(global);
  return true;
}

}  // namespace

Result<std::vector<uint8_t>> EncodePng(const CapturedBitmap& bitmap) {
  if (!bitmap.IsValid()) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  ComScope com;
  ComPtr<IWICImagingFactory> factory;
  ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  if (!factory) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  ComPtr<IWICBitmap> wicBitmap;
  const UINT stride = static_cast<UINT>(bitmap.width) * 4u;
  const UINT bufferSize = stride * static_cast<UINT>(bitmap.height);
  HRESULT hr = factory->CreateBitmapFromMemory(
      static_cast<UINT>(bitmap.width), static_cast<UINT>(bitmap.height), GUID_WICPixelFormat32bppBGRA,
      stride, bufferSize, const_cast<BYTE*>(reinterpret_cast<const BYTE*>(bitmap.pixels.data())),
      &wicBitmap);
  if (FAILED(hr)) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  ComPtr<IStream> stream;
  hr = ::CreateStreamOnHGlobal(nullptr, TRUE, &stream);
  if (FAILED(hr) || !stream) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  ComPtr<IWICBitmapEncoder> encoder;
  hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
  if (SUCCEEDED(hr)) {
    hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
  }
  ComPtr<IWICBitmapFrameEncode> frame;
  if (SUCCEEDED(hr)) {
    hr = encoder->CreateNewFrame(&frame, nullptr);
  }
  if (SUCCEEDED(hr)) {
    hr = frame->Initialize(nullptr);
  }
  if (SUCCEEDED(hr)) {
    hr = frame->SetSize(static_cast<UINT>(bitmap.width), static_cast<UINT>(bitmap.height));
  }
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  if (SUCCEEDED(hr)) {
    hr = frame->SetPixelFormat(&format);
  }
  if (SUCCEEDED(hr)) {
    hr = frame->WriteSource(wicBitmap.Get(), nullptr);
  }
  if (SUCCEEDED(hr)) {
    hr = frame->Commit();
  }
  if (SUCCEEDED(hr)) {
    hr = encoder->Commit();
  }

  std::vector<uint8_t> bytes;
  if (SUCCEEDED(hr)) {
    ReadStreamBytes(stream.Get(), &bytes);
  }

  if (!SUCCEEDED(hr) || bytes.empty()) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }
  return Ok(std::move(bytes));
}

Result<std::vector<uint8_t>> EncodeJpeg(const CapturedBitmap& bitmap, int quality) {
  if (!bitmap.IsValid()) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }
  const int clampedQuality = quality < 0 ? 0 : (quality > 100 ? 100 : quality);

  ComScope com;
  ComPtr<IWICImagingFactory> factory;
  ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  if (!factory) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  ComPtr<IWICBitmap> wicBitmap;
  const UINT stride = static_cast<UINT>(bitmap.width) * 4u;
  const UINT bufferSize = stride * static_cast<UINT>(bitmap.height);
  HRESULT hr = factory->CreateBitmapFromMemory(
      static_cast<UINT>(bitmap.width), static_cast<UINT>(bitmap.height), GUID_WICPixelFormat32bppBGRA,
      stride, bufferSize, const_cast<BYTE*>(reinterpret_cast<const BYTE*>(bitmap.pixels.data())),
      &wicBitmap);
  if (FAILED(hr)) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  // JPEG 编码器只吃 24bppBGR：先转一次，alpha 在这里被丢弃
  ComPtr<IWICFormatConverter> converter;
  hr = factory->CreateFormatConverter(&converter);
  if (SUCCEEDED(hr)) {
    hr = converter->Initialize(wicBitmap.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone,
                               nullptr, 0.f, WICBitmapPaletteTypeCustom);
  }
  if (FAILED(hr)) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  ComPtr<IStream> stream;
  hr = ::CreateStreamOnHGlobal(nullptr, TRUE, &stream);
  if (FAILED(hr) || !stream) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }

  ComPtr<IWICBitmapEncoder> encoder;
  hr = factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder);
  if (SUCCEEDED(hr)) {
    hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
  }
  ComPtr<IWICBitmapFrameEncode> frame;
  ComPtr<IPropertyBag2> properties;
  if (SUCCEEDED(hr)) {
    hr = encoder->CreateNewFrame(&frame, &properties);
  }
  if (SUCCEEDED(hr) && properties) {
    PROPBAG2 option = {};
    option.pstrName = const_cast<wchar_t*>(L"ImageQuality");
    VARIANT value;
    ::VariantInit(&value);
    value.vt = VT_R4;
    value.fltVal = static_cast<float>(clampedQuality) / 100.0f;
    // 写质量失败不致命：编码器会用自己的默认质量，图还是能存下来
    properties->Write(1, &option, &value);
    ::VariantClear(&value);
  }
  if (SUCCEEDED(hr)) {
    hr = frame->Initialize(properties.Get());
  }
  if (SUCCEEDED(hr)) {
    hr = frame->SetSize(static_cast<UINT>(bitmap.width), static_cast<UINT>(bitmap.height));
  }
  WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
  if (SUCCEEDED(hr)) {
    hr = frame->SetPixelFormat(&format);
  }
  if (SUCCEEDED(hr)) {
    hr = frame->WriteSource(converter.Get(), nullptr);
  }
  if (SUCCEEDED(hr)) {
    hr = frame->Commit();
  }
  if (SUCCEEDED(hr)) {
    hr = encoder->Commit();
  }

  std::vector<uint8_t> bytes;
  if (SUCCEEDED(hr)) {
    ReadStreamBytes(stream.Get(), &bytes);
  }
  if (!SUCCEEDED(hr) || bytes.empty()) {
    return Err<std::vector<uint8_t>>(ErrorCode::SaveFailed);
  }
  return Ok(std::move(bytes));
}

Result<CapturedBitmap> DecodePng(const std::vector<uint8_t>& bytes) {
  if (bytes.empty()) {
    return Err<CapturedBitmap>(ErrorCode::CaptureFailed);
  }
  ComScope com;
  ComPtr<IWICImagingFactory> factory;
  ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  if (!factory) {
    return Err<CapturedBitmap>(ErrorCode::CaptureFailed);
  }

  ComPtr<IStream> stream;
  stream.Attach(::SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
  if (!stream) {
    return Err<CapturedBitmap>(ErrorCode::CaptureFailed);
  }

  ComPtr<IWICBitmapDecoder> decoder;
  HRESULT hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                                &decoder);
  ComPtr<IWICBitmapFrameDecode> frame;
  if (SUCCEEDED(hr)) {
    hr = decoder->GetFrame(0, &frame);
  }
  ComPtr<IWICFormatConverter> converter;
  if (SUCCEEDED(hr)) {
    hr = factory->CreateFormatConverter(&converter);
  }
  if (SUCCEEDED(hr)) {
    hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                               nullptr, 0.f, WICBitmapPaletteTypeCustom);
  }

  UINT width = 0;
  UINT height = 0;
  if (SUCCEEDED(hr)) {
    hr = converter->GetSize(&width, &height);
  }

  CapturedBitmap bitmap;
  if (SUCCEEDED(hr)) {
    bitmap.width = static_cast<int>(width);
    bitmap.height = static_cast<int>(height);
    const UINT stride = width * 4u;
    bitmap.pixels.assign(static_cast<size_t>(width) * height, 0);
    hr = converter->CopyPixels(nullptr, stride, stride * height,
                               reinterpret_cast<BYTE*>(bitmap.pixels.data()));
  }

  if (!SUCCEEDED(hr)) {
    return Err<CapturedBitmap>(ErrorCode::CaptureFailed);
  }
  return Ok(std::move(bitmap));
}

Result<void> WritePngToClipboard(const std::vector<uint8_t>& pngBytes, int retries,
                                 int retryDelayMs) {
  if (pngBytes.empty()) {
    return Err(ErrorCode::ClipboardUnsupported);
  }
  const UINT format = ::RegisterClipboardFormatW(kPngClipboardFormatName);
  if (format == 0) {
    return Err(ErrorCode::ClipboardWriteFailed);
  }

  std::vector<uint8_t> copy = pngBytes;
  HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, copy.size());
  if (memory == nullptr) {
    return Err(ErrorCode::ClipboardWriteFailed);
  }
  void* data = ::GlobalLock(memory);
  if (data == nullptr) {
    ::GlobalFree(memory);
    return Err(ErrorCode::ClipboardWriteFailed);
  }
  std::memcpy(data, copy.data(), copy.size());
  ::GlobalUnlock(memory);

  bool busy = false;
  bool opened = false;
  for (int attempt = 0; attempt <= retries; ++attempt) {
    if (::OpenClipboard(nullptr) != 0) {
      opened = true;
      break;
    }
    busy = true;
    if (attempt < retries) {
      ::Sleep(static_cast<DWORD>(retryDelayMs));
    }
  }
  if (!opened) {
    ::GlobalFree(memory);
    return Err(busy ? ErrorCode::ClipboardBusy : ErrorCode::ClipboardWriteFailed);
  }

  // 不调用 EmptyClipboard：DIBV5 已经写过，这里只是追加 PNG 视图
  const BOOL ok = ::SetClipboardData(format, memory) != nullptr;
  ::CloseClipboard();
  if (!ok) {
    ::GlobalFree(memory);
    return Err(ErrorCode::ClipboardWriteFailed);
  }
  return Ok();
}

Result<void> CopyBitmapToClipboard(const CapturedBitmap& bitmap) {
  // 文本类程序优先读 PNG，绘图类程序读 DIBV5：两种都写，兼容性最好
  const Result<void> dib = WriteBitmapToClipboard(bitmap);
  if (dib.IsErr()) {
    return dib;
  }
  const Result<std::vector<uint8_t>> png = EncodePng(bitmap);
  if (png.IsErr()) {
    return Ok();  // PNG 失败不影响 DIBV5 已成功
  }
  const Result<void> pngWrite = WritePngToClipboard(png.value());
  if (pngWrite.IsErr()) {
    return Ok();
  }
  return Ok();
}

}  // namespace xcap

