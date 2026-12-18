// Copyright (c) 2026 Henry Frodsham
#include "render/RmlUiBackend.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace {
// RmlUi's colours and textures are premultiplied
constexpr uint64_t kPremultiplied = BGFX_STATE_BLEND_FUNC(
    BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);
constexpr uint64_t kWriteColour = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
constexpr uint64_t kRmlState = kWriteColour | kPremultiplied;

struct RmlGeometry {
  bgfx::VertexBufferHandle Vertices = BGFX_INVALID_HANDLE;
  bgfx::IndexBufferHandle Indices = BGFX_INVALID_HANDLE;
};

bgfx::TextureHandle ToTexture(Rml::TextureHandle Handle) {
  // handles are offset by one, since RmlUi takes 0 as no texture
  return bgfx::TextureHandle{static_cast<uint16_t>(Handle - 1)};
}
Rml::TextureHandle FromTexture(bgfx::TextureHandle Handle) {
  return bgfx::isValid(Handle) ? Rml::TextureHandle(Handle.idx) + 1 : 0;
}
}  // namespace

std::filesystem::path UiFontPath() {
  return std::filesystem::current_path() / "resources" / "font" /
         "Marcellus-Regular.ttf";
}

std::filesystem::path UiFallbackFontPath() {
  return std::filesystem::current_path() / "resources" / "font" /
         "DejaVuSans.ttf";
}

double RmlUiSystem::GetElapsedTime() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                       Start)
      .count();
}

bool RmlUiSystem::LogMessage(Rml::Log::Type Type,
                             const Rml::String& Message) {
  if (Type == Rml::Log::LT_ERROR || Type == Rml::Log::LT_ASSERT ||
      Type == Rml::Log::LT_WARNING) {
    Reporter.Report(
        ErrorDetail::CreateError(ErrorCode::UI_LIBRARY_MESSAGE, Message));
  }
  // false would break into the debugger on an assert
  return true;
}

void RmlUiRenderer::UseProgram(bgfx::ProgramHandle UiProgram,
                               bgfx::UniformHandle TextureSampler) {
  Program = UiProgram;
  Sampler = TextureSampler;
}

void RmlUiRenderer::BeginContext(bgfx::ViewId UiView, int Left, int Top,
                                 int Width, int Height, int LaidOutWidth,
                                 int LaidOutHeight) {
  View = UiView;
  ViewLeft = Left;
  ViewTop = Top;
  ViewWidth = std::max(Width, 1);
  ViewHeight = std::max(Height, 1);
  LayoutWidth = std::max(LaidOutWidth, 1);
  LayoutHeight = std::max(LaidOutHeight, 1);
  Scissoring = false;
  HasTransform = false;
  Draws = 0;
}

void RmlUiRenderer::Destroy() {
  if (bgfx::isValid(White)) {
    bgfx::destroy(White);
    White = BGFX_INVALID_HANDLE;
    --LiveTextures;
  }
}

void RmlUiRenderer::EnsureLayout() {
  if (Layout.getStride() == 0) {
    // as Rml::Vertex lays one out
    Layout.begin()
        .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
  }
  if (!bgfx::isValid(White)) {
    const Rml::byte Pixel[4] = {255, 255, 255, 255};
    White = MakeTexture(Pixel, 1, 1);
  }
}

Rml::CompiledGeometryHandle RmlUiRenderer::CompileGeometry(
    Rml::Span<const Rml::Vertex> Vertices, Rml::Span<const int> Indices) {
  static_assert(sizeof(Rml::Vertex) == 20);
  EnsureLayout();
  auto* Geometry = new RmlGeometry;
  Geometry->Vertices = bgfx::createVertexBuffer(
      bgfx::copy(Vertices.data(),
                 static_cast<uint32_t>(Vertices.size() * sizeof(Rml::Vertex))),
      Layout);
  Geometry->Indices = bgfx::createIndexBuffer(
      bgfx::copy(Indices.data(),
                 static_cast<uint32_t>(Indices.size() * sizeof(int))),
      BGFX_BUFFER_INDEX32);
  return reinterpret_cast<Rml::CompiledGeometryHandle>(Geometry);
}

void RmlUiRenderer::RenderGeometry(Rml::CompiledGeometryHandle Handle,
                                   Rml::Vector2f Translation,
                                   Rml::TextureHandle Texture) {
  const auto* Geometry = reinterpret_cast<const RmlGeometry*>(Handle);
  if (Geometry == nullptr || !bgfx::isValid(Program)) {
    return;
  }
  const bgfx::TextureHandle Bound = Texture != 0 ? ToTexture(Texture) : White;
  // an invalid handle would index past bgfx's texture table
  if (!bgfx::isValid(Bound)) {
    return;
  }
  // pixels, moved by Translation and the element's own transform, then
  // scaled down into the view's 0 to 1 space
  Rml::Matrix4f Model =
      Rml::Matrix4f::Scale(1.f / LayoutWidth, 1.f / LayoutHeight, 1.f);
  if (HasTransform) Model *= Transform;
  Model *= Rml::Matrix4f::Translate(Translation.x, Translation.y, 0.f);
  bgfx::setTransform(Model.data());

  if (Scissoring) {
    // from the layout's pixels to the viewport's, in the window
    const float X = static_cast<float>(ViewWidth) / LayoutWidth;
    const float Y = static_cast<float>(ViewHeight) / LayoutHeight;
    auto Px = [](float V) { return static_cast<uint16_t>(std::max(V, 0.f)); };
    bgfx::setScissor(Px(ViewLeft + Scissor.Left() * X),
                     Px(ViewTop + Scissor.Top() * Y),
                     Px((Scissor.Right() - Scissor.Left()) * X),
                     Px((Scissor.Bottom() - Scissor.Top()) * Y));
  }
  bgfx::setVertexBuffer(0, Geometry->Vertices);
  bgfx::setIndexBuffer(Geometry->Indices);
  bgfx::setTexture(0, Sampler, Bound);
  bgfx::setState(kRmlState);
  bgfx::submit(View, Program);
  ++Draws;
}

void RmlUiRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle Handle) {
  auto* Geometry = reinterpret_cast<RmlGeometry*>(Handle);
  if (Geometry == nullptr) return;
  if (bgfx::isValid(Geometry->Vertices)) bgfx::destroy(Geometry->Vertices);
  if (bgfx::isValid(Geometry->Indices)) bgfx::destroy(Geometry->Indices);
  delete Geometry;
}

bgfx::TextureHandle RmlUiRenderer::MakeTexture(const Rml::byte* Rgba,
                                               int Width, int Height) {
  const bgfx::TextureHandle Made = bgfx::createTexture2D(
      static_cast<uint16_t>(Width), static_cast<uint16_t>(Height), false, 1,
      bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
      bgfx::copy(Rgba, static_cast<uint32_t>(Width * Height * 4)));
  if (bgfx::isValid(Made)) {
    ++LiveTextures;
  } else {
    Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::UI_LIBRARY_MESSAGE,
        "texture creation failed, " + std::to_string(LiveTextures) +
            " UI textures live"));
  }
  return Made;
}

Rml::TextureHandle RmlUiRenderer::LoadTexture(Rml::Vector2i& Dimensions,
                                              const Rml::String& Source) {
  Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::UI_LIBRARY_MESSAGE, "images aren't supported: " + Source));
  return 0;
}

Rml::TextureHandle RmlUiRenderer::GenerateTexture(
    Rml::Span<const Rml::byte> Source, Rml::Vector2i Dimensions) {
  if (Source.size() < static_cast<size_t>(Dimensions.x * Dimensions.y * 4)) {
    return 0;
  }
  return FromTexture(MakeTexture(Source.data(), Dimensions.x, Dimensions.y));
}

void RmlUiRenderer::ReleaseTexture(Rml::TextureHandle Texture) {
  if (Texture != 0) {
    bgfx::destroy(ToTexture(Texture));
    --LiveTextures;
  }
}

void RmlUiRenderer::EnableScissorRegion(bool Enable) { Scissoring = Enable; }

void RmlUiRenderer::SetScissorRegion(Rml::Rectanglei Region) {
  Scissor = Region;
}

void RmlUiRenderer::SetTransform(const Rml::Matrix4f* NewTransform) {
  HasTransform = NewTransform != nullptr;
  if (HasTransform) Transform = *NewTransform;
}
