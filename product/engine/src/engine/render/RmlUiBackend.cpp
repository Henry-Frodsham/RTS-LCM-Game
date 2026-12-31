// Copyright (c) 2026 Henry Frodsham
#include "engine/render/RmlUiBackend.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {
// RmlUi's colours and textures are premultiplied
constexpr uint64_t kPremultiplied = BGFX_STATE_BLEND_FUNC(
    BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);
constexpr uint64_t kWriteColour = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
constexpr uint64_t kRmlState = kWriteColour | kPremultiplied;

struct RmlGeometry {
  std::vector<Rml::Vertex> Vertices;
  std::vector<int> Indices;
};

// a texture coordinate no texture has. fs_rml draws such a vertex in its own
// colour alone, so a box can share a draw with the text on it
constexpr float kUntextured = -1.f;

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
  BatchVertices.clear();
  BatchIndices.clear();
  BatchTexture = BGFX_INVALID_HANDLE;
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
  auto* Geometry = new RmlGeometry{{Vertices.begin(), Vertices.end()},
                                   {Indices.begin(), Indices.end()}};
  return reinterpret_cast<Rml::CompiledGeometryHandle>(Geometry);
}

void RmlUiRenderer::RenderGeometry(Rml::CompiledGeometryHandle Handle,
                                   Rml::Vector2f Translation,
                                   Rml::TextureHandle Texture) {
  const auto* Geometry = reinterpret_cast<const RmlGeometry*>(Handle);
  if (Geometry == nullptr || !bgfx::isValid(Program)) {
    return;
  }
  if (Texture != 0) {
    const bgfx::TextureHandle Bound = ToTexture(Texture);
    // an invalid handle would index past bgfx's texture table
    if (!bgfx::isValid(Bound)) {
      return;
    }
    if (bgfx::isValid(BatchTexture) && BatchTexture.idx != Bound.idx) Flush();
    BatchTexture = Bound;
  }
  const auto First = static_cast<uint32_t>(BatchVertices.size());
  for (Rml::Vertex Vertex : Geometry->Vertices) {
    Vertex.position += Translation;
    if (Texture == 0) Vertex.tex_coord = {kUntextured, kUntextured};
    BatchVertices.push_back(Vertex);
  }
  for (const int Index : Geometry->Indices) {
    BatchIndices.push_back(First + static_cast<uint32_t>(Index));
  }
}

void RmlUiRenderer::EndContext() { Flush(); }

void RmlUiRenderer::Flush() {
  if (BatchIndices.empty()) {
    BatchVertices.clear();
    BatchTexture = BGFX_INVALID_HANDLE;
    return;
  }
  static_assert(sizeof(Rml::Vertex) == 20);
  EnsureLayout();
  // pixels, moved by the element's own transform, then scaled down into the
  // view's 0 to 1 space
  Rml::Matrix4f Model =
      Rml::Matrix4f::Scale(1.f / LayoutWidth, 1.f / LayoutHeight, 1.f);
  if (HasTransform) Model *= Transform;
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

  const auto VertexCount = static_cast<uint32_t>(BatchVertices.size());
  const auto IndexCount = static_cast<uint32_t>(BatchIndices.size());
  const size_t VertexBytes = VertexCount * sizeof(Rml::Vertex);
  const size_t IndexBytes = IndexCount * sizeof(uint32_t);
  bgfx::VertexBufferHandle OwnVertices = BGFX_INVALID_HANDLE;
  bgfx::IndexBufferHandle OwnIndices = BGFX_INVALID_HANDLE;
  if (bgfx::getAvailTransientVertexBuffer(VertexCount, Layout) ==
          VertexCount &&
      bgfx::getAvailTransientIndexBuffer(IndexCount, true) == IndexCount) {
    bgfx::TransientVertexBuffer Vertices;
    bgfx::TransientIndexBuffer Indices;
    bgfx::allocTransientVertexBuffer(&Vertices, VertexCount, Layout);
    bgfx::allocTransientIndexBuffer(&Indices, IndexCount, true);
    std::memcpy(Vertices.data, BatchVertices.data(), VertexBytes);
    std::memcpy(Indices.data, BatchIndices.data(), IndexBytes);
    bgfx::setVertexBuffer(0, &Vertices);
    bgfx::setIndexBuffer(&Indices);
  } else {
    // the scene has used up the frame's scratch space (facing arrows and
    // roads are drawn from it), and the UI has to be drawn all the same
    OwnVertices = bgfx::createVertexBuffer(
        bgfx::copy(BatchVertices.data(), static_cast<uint32_t>(VertexBytes)),
        Layout);
    OwnIndices = bgfx::createIndexBuffer(
        bgfx::copy(BatchIndices.data(), static_cast<uint32_t>(IndexBytes)),
        BGFX_BUFFER_INDEX32);
    bgfx::setVertexBuffer(0, OwnVertices);
    bgfx::setIndexBuffer(OwnIndices);
  }
  bgfx::setTexture(0, Sampler,
                   bgfx::isValid(BatchTexture) ? BatchTexture : White);
  bgfx::setState(kRmlState);
  bgfx::submit(View, Program);
  ++Draws;
  // bgfx keeps them until the frame that uses them is drawn
  if (bgfx::isValid(OwnVertices)) bgfx::destroy(OwnVertices);
  if (bgfx::isValid(OwnIndices)) bgfx::destroy(OwnIndices);

  BatchVertices.clear();
  BatchIndices.clear();
  BatchTexture = BGFX_INVALID_HANDLE;
}

void RmlUiRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle Handle) {
  delete reinterpret_cast<RmlGeometry*>(Handle);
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
    // what is gathered may be drawn with it
    if (BatchTexture.idx == ToTexture(Texture).idx) Flush();
    bgfx::destroy(ToTexture(Texture));
    --LiveTextures;
  }
}

void RmlUiRenderer::EnableScissorRegion(bool Enable) {
  if (Enable != Scissoring) Flush();
  Scissoring = Enable;
}

void RmlUiRenderer::SetScissorRegion(Rml::Rectanglei Region) {
  if (Scissoring && Region != Scissor) Flush();
  Scissor = Region;
}

void RmlUiRenderer::SetTransform(const Rml::Matrix4f* NewTransform) {
  Flush();
  HasTransform = NewTransform != nullptr;
  if (HasTransform) Transform = *NewTransform;
}
