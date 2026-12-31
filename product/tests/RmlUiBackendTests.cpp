// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <iostream>
#include <sstream>
#include <string>

#include "engine/render/RenderSystem.h"
#include "engine/render/RmlUiBackend.h"

// RmlUi lays the UI out and RmlUiRenderer draws it with bgfx, in a context
// for each viewport (RenderSystem::GetUiContext)

namespace {
// points std::cout, where errors are logged, at a string while it lives
class CapturedCout {
 public:
  CapturedCout() : Previous(std::cout.rdbuf(Captured.rdbuf())) {}
  ~CapturedCout() { std::cout.rdbuf(Previous); }
  std::string Text() const { return Captured.str(); }

 private:
  std::ostringstream Captured;
  std::streambuf* Previous;
};

size_t Occurrences(const std::string& Text, const std::string& Of) {
  size_t Count = 0;
  for (size_t At = Text.find(Of); At != std::string::npos;
       At = Text.find(Of, At + 1)) {
    ++Count;
  }
  return Count;
}

// a red box with a caption, 200 by 100 pixels at (50, 40)
const char* kBoxDocument = R"(
<rml>
<head><style>
  body { width: 100%; height: 100%; font-family: "DejaVu Sans"; }
  #box { position: absolute; left: 50px; top: 40px; width: 200px;
         height: 100px; background-color: #ff0000; font-size: 20px; }
</style></head>
<body><div id="box">press me</div></body>
</rml>)";

// a document loaded into the primary viewport's context for one test, and
// closed after it
struct UiFixture {
  RenderSystem& RS = RenderSystem::GetInstance();
  Rml::Context* Context = nullptr;
  Rml::ElementDocument* Document = nullptr;

  UiFixture() {
    RS.Init();
    Context = RS.GetUiContext(RS.GetPrimaryViewport());
    REQUIRE(Context != nullptr);
    Context->SetDimensions(Rml::Vector2i(800, 600));
    Document = Context->LoadDocumentFromMemory(kBoxDocument);
    REQUIRE(Document != nullptr);
    Document->Show();
    Context->Update();
  }
  ~UiFixture() {
    Document->Close();
    Context->Update();
  }
};
}  // namespace

TEST_CASE("RmlUiSystem - its warnings and errors are reported, the rest are "
          "not, and none stops the game") {
  RmlUiSystem System;
  std::string Text;
  {
    CapturedCout Out;
    CHECK(System.LogMessage(Rml::Log::LT_ERROR, "broken rcss"));
    CHECK(System.LogMessage(Rml::Log::LT_WARNING, "odd property"));
    CHECK(System.LogMessage(Rml::Log::LT_INFO, "loaded fine"));
    CHECK(System.LogMessage(Rml::Log::LT_ASSERT, "an assert"));
    Text = Out.Text();
  }
  CHECK_EQ(Occurrences(Text, "4033"), 3u);
  CHECK_NE(Text.find("broken rcss"), std::string::npos);
  CHECK_EQ(Text.find("loaded fine"), std::string::npos);

  const double First = System.GetElapsedTime();
  CHECK_GE(First, 0.0);
  CHECK_GE(System.GetElapsedTime(), First);
}

TEST_CASE("RenderSystem - each viewport has a UI context of its own, and "
          "there is one shared by them all") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  Rml::Context* Primary = RS.GetUiContext(RS.GetPrimaryViewport());
  REQUIRE(Primary != nullptr);

  ViewPortController* Second = RS.CreateViewPort();
  Rml::Context* SecondContext = RS.GetUiContext(Second);
  REQUIRE(SecondContext != nullptr);
  CHECK_NE(SecondContext, Primary);
  CHECK_NE(SecondContext->GetName(), Primary->GetName());

  CHECK_EQ(RS.GetUiContext(nullptr), nullptr);
  // and the overlays drawn over every viewport have one of their own
  REQUIRE(RS.GetSharedUiContext() != nullptr);
  CHECK_NE(RS.GetSharedUiContext(), Primary);
}

TEST_CASE("RmlUiRenderer - a document is laid out and drawn through bgfx") {
  UiFixture F;
  RmlUiRenderer& Renderer = F.RS.GetRmlRenderer();

  Renderer.BeginContext(1, 0, 0, 800, 600, 800, 600);
  CHECK_EQ(Renderer.DrawsThisContext(), 0);
  F.Context->Render();
  Renderer.EndContext();
  // the box shares a draw with its caption's glyphs
  const int Draws = Renderer.DrawsThisContext();
  CHECK_GE(Draws, 1);
  // and there is nothing left to draw
  Renderer.EndContext();
  CHECK_EQ(Renderer.DrawsThisContext(), Draws);

  // a new context starts its count again
  Renderer.BeginContext(1, 0, 0, 800, 600, 800, 600);
  CHECK_EQ(Renderer.DrawsThisContext(), 0);
}

TEST_CASE("RmlUiRenderer - a draw with a texture bgfx can't resolve is "
          "skipped") {
  UiFixture F;
  RmlUiRenderer& Renderer = F.RS.GetRmlRenderer();
  const Rml::Vertex Corners[3] = {};
  const int Order[3] = {0, 1, 2};
  const Rml::CompiledGeometryHandle Geometry = Renderer.CompileGeometry(
      Rml::Span<const Rml::Vertex>(Corners, 3), Rml::Span<const int>(Order, 3));

  Renderer.BeginContext(1, 0, 0, 800, 600, 800, 600);
  // handle 0x10000 maps to bgfx's invalid index, 0xFFFF
  Renderer.RenderGeometry(Geometry, Rml::Vector2f(0.f, 0.f), 0x10000);
  Renderer.EndContext();
  CHECK_EQ(Renderer.DrawsThisContext(), 0);
  Renderer.RenderGeometry(Geometry, Rml::Vector2f(0.f, 0.f), 0);
  Renderer.EndContext();
  CHECK_EQ(Renderer.DrawsThisContext(), 1);
  Renderer.ReleaseGeometry(Geometry);
}

TEST_CASE("RmlUiRenderer - pieces share a draw until the texture, scissor or "
          "transform changes") {
  UiFixture F;
  RmlUiRenderer& Renderer = F.RS.GetRmlRenderer();
  const Rml::Vertex Corners[3] = {};
  const int Order[3] = {0, 1, 2};
  const Rml::CompiledGeometryHandle Piece = Renderer.CompileGeometry(
      Rml::Span<const Rml::Vertex>(Corners, 3), Rml::Span<const int>(Order, 3));
  const Rml::byte White[4] = {255, 255, 255, 255};
  const auto Texture = [&]() {
    return Renderer.GenerateTexture(Rml::Span<const Rml::byte>(White, 4),
                                    Rml::Vector2i(1, 1));
  };
  const Rml::TextureHandle One = Texture();
  const Rml::TextureHandle Two = Texture();
  const auto Draw = [&](Rml::TextureHandle With) {
    Renderer.RenderGeometry(Piece, Rml::Vector2f(1.f, 2.f), With);
  };
  const auto Begin = [&]() {
    Renderer.BeginContext(1, 0, 0, 800, 600, 800, 600);
  };
  const auto DrawsMade = [&]() {
    Renderer.EndContext();
    return Renderer.DrawsThisContext();
  };

  // untextured pieces go with any texture, but two textures don't mix
  Begin();
  for (const Rml::TextureHandle With : {Rml::TextureHandle(0), One,
                                        Rml::TextureHandle(0), One}) {
    Draw(With);
  }
  CHECK_EQ(DrawsMade(), 1);
  Begin();
  Draw(One);
  Draw(Two);
  Draw(One);
  CHECK_EQ(DrawsMade(), 3);

  // told the scissor it already has, it goes on gathering
  Begin();
  Draw(One);
  Renderer.SetScissorRegion(Rml::Rectanglei::FromSize({10, 10}));
  Renderer.EnableScissorRegion(true);
  Draw(One);
  Renderer.SetScissorRegion(Rml::Rectanglei::FromSize({10, 10}));
  Renderer.EnableScissorRegion(true);
  Draw(One);
  Renderer.SetScissorRegion(Rml::Rectanglei::FromSize({20, 10}));
  Draw(One);
  CHECK_EQ(DrawsMade(), 3);

  Begin();
  Draw(One);
  const Rml::Matrix4f Turn = Rml::Matrix4f::Identity();
  Renderer.SetTransform(&Turn);
  Draw(One);
  Renderer.SetTransform(nullptr);
  CHECK_EQ(DrawsMade(), 2);

  // a texture going away is drawn with first, and what a context left
  // undrawn isn't drawn in the next
  Begin();
  Draw(Two);
  Renderer.ReleaseTexture(Two);
  CHECK_EQ(Renderer.DrawsThisContext(), 1);
  Draw(One);
  Begin();
  CHECK_EQ(DrawsMade(), 0);
  Renderer.ReleaseTexture(One);
  Renderer.ReleaseGeometry(Piece);
}

TEST_CASE("RmlUiRenderer - the context's hit tests find the box where it was "
          "laid out, edges and all, and nothing outside it") {
  UiFixture F;
  F.Context->ProcessMouseMove(100, 80, 0);
  REQUIRE(F.Context->GetHoverElement() != nullptr);
  CHECK_EQ(F.Context->GetHoverElement()->GetId(), "box");

  F.Context->ProcessMouseMove(249, 139, 0);
  CHECK_EQ(F.Context->GetHoverElement()->GetId(), "box");

  F.Context->ProcessMouseMove(260, 80, 0);
  CHECK_NE(F.Context->GetHoverElement()->GetId(), "box");
  F.Context->ProcessMouseLeave();
}

TEST_CASE("RmlUiRenderer - textures it can't make are refused, and images "
          "are reported") {
  RenderSystem::GetInstance().Init();
  RmlUiRenderer& Renderer = RenderSystem::GetInstance().GetRmlRenderer();

  // two by two RGBA wants 16 bytes
  const Rml::byte Short[8] = {};
  CHECK_EQ(Renderer.GenerateTexture(Rml::Span<const Rml::byte>(Short, 8),
                                    Rml::Vector2i(2, 2)),
           0u);
  const Rml::byte Whole[16] = {};
  const Rml::TextureHandle Made = Renderer.GenerateTexture(
      Rml::Span<const Rml::byte>(Whole, 16), Rml::Vector2i(2, 2));
  CHECK_NE(Made, 0u);
  const int Live = Renderer.LiveTextureCount();
  Renderer.ReleaseTexture(Made);
  CHECK_EQ(Renderer.LiveTextureCount(), Live - 1);

  CapturedCout Out;
  Rml::Vector2i Size(0, 0);
  CHECK_EQ(Renderer.LoadTexture(Size, "picture.png"), 0u);
  CHECK_EQ(Occurrences(Out.Text(), "4033"), 1u);
  CHECK_NE(Out.Text().find("picture.png"), std::string::npos);
}

TEST_CASE("UI font - Marcellus is the UI's face, DejaVu Sans draws what it "
          "can't, and a family never loaded falls back to DejaVu Sans") {
  UiFixture F;
  Rml::ElementDocument* Doc = F.Context->LoadDocumentFromMemory(R"(
<rml><head><style>
  body { font-family: Marcellus; font-size: 20px; }
  span { display: inline-block; }
</style></head><body>
  <span id="ui">Main Menu</span>
  <span id="dejavu" style="font-family: 'DejaVu Sans'">Main Menu</span>
  <span id="unknown" style="font-family: 'No Such Font'">Main Menu</span>
  <span id="cyrillic">&#x416;</span>
</body></rml>)");
  REQUIRE(Doc != nullptr);
  Doc->Show();
  F.Context->Update();
  const auto Width = [Doc](const char* Id) {
    Rml::Element* Span = Doc->GetElementById(Id);
    REQUIRE(Span != nullptr);
    return Span->GetOffsetWidth();
  };

  CHECK_GT(Width("ui"), 0.f);
  CHECK_NE(Width("ui"), doctest::Approx(Width("dejavu")));
  CHECK_EQ(Width("unknown"), doctest::Approx(Width("dejavu")));
  // Cyrillic is beyond Marcellus, so the fallback draws it
  CHECK_GT(Width("cyrillic"), 0.f);
  Doc->Close();
  F.Context->Update();
}
