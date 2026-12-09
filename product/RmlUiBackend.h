// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <RmlUi/Core.h>

#include <chrono>
#include <string>

#include "BgfxInclude.h"
#include "ErrorReporter.h"

// what RmlUi (MIT, https://github.com/mikke89/RmlUi) needs from the game to
// lay out and draw its documents: the time and a log (RmlUiSystem), and a
// way to draw triangles (RmlUiRenderer). RmlUi draws nothing itself

// RmlUi's clock and log. its warnings and errors go to the game's reporter
class RmlUiSystem : public Rml::SystemInterface {
 public:
  double GetElapsedTime() override;
  bool LogMessage(Rml::Log::Type Type, const Rml::String& Message) override;

 private:
  std::chrono::steady_clock::time_point Start =
      std::chrono::steady_clock::now();
  ErrorReporter Reporter;
};

// draws RmlUi's geometry with bgfx: each compiled piece a vertex and index
// buffer of its own, in a viewport's UI view, through the Rml program
// (vs_rml + fs_rml). RmlUi's coordinates are the viewport's pixels; the UI
// view's projection is the viewport's 0 to 1 space (RenderSystem.cpp's
// UiProjection), so each draw is scaled down by the viewport's size.
//
// render thread only, like the rest of the renderer
class RmlUiRenderer : public Rml::RenderInterface {
 public:
  // the program and sampler to draw with, made once bgfx runs. until then,
  // and with no GPU, geometry is compiled but never drawn
  void UseProgram(bgfx::ProgramHandle Program, bgfx::UniformHandle Sampler);

  // where the next context's Render draws: its UI view and its viewport's
  // pixel rectangle in the window
  void BeginContext(bgfx::ViewId View, int Left, int Top, int Width,
                    int Height);

  // frees the white texture. RmlUi has released everything else by then
  void Destroy();

  Rml::CompiledGeometryHandle CompileGeometry(
      Rml::Span<const Rml::Vertex> Vertices,
      Rml::Span<const int> Indices) override;
  void RenderGeometry(Rml::CompiledGeometryHandle Geometry,
                      Rml::Vector2f Translation,
                      Rml::TextureHandle Texture) override;
  void ReleaseGeometry(Rml::CompiledGeometryHandle Geometry) override;

  // the UI has no images: reported, and nothing drawn
  Rml::TextureHandle LoadTexture(Rml::Vector2i& Dimensions,
                                 const Rml::String& Source) override;
  // RGBA, premultiplied, as RmlUi hands over its font glyphs
  Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> Source,
                                     Rml::Vector2i Dimensions) override;
  void ReleaseTexture(Rml::TextureHandle Texture) override;

  void EnableScissorRegion(bool Enable) override;
  void SetScissorRegion(Rml::Rectanglei Region) override;
  void SetTransform(const Rml::Matrix4f* Transform) override;

  // how many draws have been submitted since BeginContext. for tests
  int DrawsThisContext() const { return Draws; }

 private:
  bgfx::ProgramHandle Program = BGFX_INVALID_HANDLE;
  bgfx::UniformHandle Sampler = BGFX_INVALID_HANDLE;
  bgfx::TextureHandle White = BGFX_INVALID_HANDLE;
  bgfx::VertexLayout Layout;

  bgfx::ViewId View = 0;
  int ViewLeft = 0, ViewTop = 0, ViewWidth = 1, ViewHeight = 1;

  bool Scissoring = false;
  Rml::Rectanglei Scissor;
  bool HasTransform = false;
  Rml::Matrix4f Transform;
  int Draws = 0;
  ErrorReporter Reporter;

  // made on first use, so the layout and the white texture wait for bgfx
  void EnsureLayout();
  bgfx::TextureHandle MakeTexture(const Rml::byte* Rgba, int Width,
                                  int Height);
};
