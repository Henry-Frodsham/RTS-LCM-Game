// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "RenderColours.h"
#include "ShaderLibrary.h"

// the bgfx shaders and the colours that replace Ogre's material scripts.
// nothing draws with them yet: these check the build compiled every shader,
// that bgfx takes them and links each program with the uniforms the
// renderer will set, and that the colours are the ones the materials held

namespace {
constexpr ShaderProgram kAllPrograms[] = {
    ShaderProgram::Globe, ShaderProgram::Unit, ShaderProgram::OwnerOnly,
    ShaderProgram::UiColour, ShaderProgram::UiText};

std::filesystem::path Dx11() {
  return ShaderLibrary::Directory(bgfx::RendererType::Direct3D11);
}

// bgfx running on its backend that draws nothing, which still reads every
// shader it is given
struct NoopBgfx {
  bool Running = false;
  NoopBgfx() {
    bgfx::Init Init;
    Init.type = bgfx::RendererType::Noop;
    Init.resolution.width = 64;
    Init.resolution.height = 64;
    Running = bgfx::init(Init);
  }
  ~NoopBgfx() {
    if (Running) {
      bgfx::shutdown();
    }
  }
};

// sorted and joined with spaces, so a mismatch prints readably. a sampler
// is listed twice on Direct3D 11, once for its sampler state and once for
// its texture, under the one name, so repeats are dropped
std::string UniformNames(bgfx::ShaderHandle Shader) {
  bgfx::UniformHandle Handles[16];
  const uint16_t Count = bgfx::getShaderUniforms(Shader, Handles, 16);
  std::vector<std::string> Names;
  for (uint16_t Index = 0; Index < Count; ++Index) {
    bgfx::UniformInfo Info;
    bgfx::getUniformInfo(Handles[Index], Info);
    Names.emplace_back(Info.name);
  }
  std::sort(Names.begin(), Names.end());
  Names.erase(std::unique(Names.begin(), Names.end()), Names.end());
  std::string Joined;
  for (const std::string& Name : Names) {
    Joined += (Joined.empty() ? "" : " ") + Name;
  }
  return Joined;
}
}  // namespace

TEST_CASE("ShaderLibrary - every program's shaders were compiled for "
          "Direct3D 11") {
  REQUIRE_FALSE(Dx11().empty());
  CHECK(ShaderLibrary::Directory(bgfx::RendererType::Vulkan).empty());

  for (ShaderProgram Program : kAllPrograms) {
    const ShaderProgramSource Source = ShaderLibrary::SourceOf(Program);
    for (const char* Name : {Source.Vertex, Source.Fragment}) {
      CAPTURE(Name);
      std::string Why;
      const std::vector<unsigned char> Bytes =
          ShaderLibrary::ReadBinary(Dx11(), Name, &Why);
      REQUIRE_MESSAGE(Bytes.size() > 4, Why);
      // bgfx's header: VSH or FSH, then the format's version
      const char Kind = Name[0] == 'v' ? 'V' : 'F';
      CHECK(Bytes[0] == Kind);
      CHECK(Bytes[1] == 'S');
      CHECK(Bytes[2] == 'H');
    }
  }

  std::string Why;
  CHECK(ShaderLibrary::ReadBinary(Dx11(), "vs_missing", &Why).empty());
  CHECK(Why.find("vs_missing.bin") != std::string::npos);
}

TEST_CASE("ShaderLibrary - bgfx takes every shader, sees the uniforms the "
          "renderer sets, and links every program") {
  NoopBgfx Bgfx;
  REQUIRE(Bgfx.Running);

  auto Load = [](const char* Name) {
    std::vector<unsigned char> Bytes =
        ShaderLibrary::ReadBinary(Dx11(), Name, nullptr);
    return bgfx::createShader(
        bgfx::copy(Bytes.data(), static_cast<uint32_t>(Bytes.size())));
  };
  struct Expected {
    const char* Name;
    std::string Uniforms;
  };
  // u_modelViewProj is bgfx's own, set from the view and transform
  const Expected Shaders[] = {
      {"fs_unit", "u_ownedColour u_owner"},
      {"fs_owner_only", "u_colour u_owner"},
      {"fs_text", "s_glyphs"},
      {"fs_colour", ""},
  };
  for (const Expected& Shader : Shaders) {
    CAPTURE(std::string(Shader.Name));
    bgfx::ShaderHandle Handle = Load(Shader.Name);
    REQUIRE(bgfx::isValid(Handle));
    CHECK(UniformNames(Handle) == Shader.Uniforms);
    bgfx::destroy(Handle);
  }

  ShaderLibrary Library;
  std::string Why;
  CHECK_MESSAGE(Library.Load(bgfx::RendererType::Direct3D11, &Why), Why);
  for (ShaderProgram Program : kAllPrograms) {
    CHECK(bgfx::isValid(Library.Get(Program)));
  }
  Library.Destroy();
  CHECK_FALSE(bgfx::isValid(Library.Get(ShaderProgram::Unit)));

  // a backend with nothing compiled for it is refused by name
  CHECK_FALSE(Library.Load(bgfx::RendererType::Vulkan, &Why));
  CHECK(Why.find("Vulkan") != std::string::npos);
}

TEST_CASE("RenderColours - each UI colour is the one its material script "
          "held") {
  const std::filesystem::path Materials =
      std::filesystem::current_path() / "resources" / "simple" / "mat";
  int Checked = 0;
  for (const auto& Entry : std::filesystem::directory_iterator(Materials)) {
    if (Entry.path().extension() != ".material") {
      continue;
    }
    const std::string Name = Entry.path().stem().string();
    CAPTURE(Name);
    std::ifstream In(Entry.path());
    std::string Line;
    Rgba FromScript;
    bool Found = false;
    while (std::getline(In, Line)) {
      const auto At = Line.find("colour_op_ex source1 src_manual src_current");
      if (At == std::string::npos) {
        continue;
      }
      std::istringstream Values(Line.substr(At + 44));
      Values >> FromScript.R >> FromScript.G >> FromScript.B;
      Found = true;
    }
    REQUIRE(Found);

    Rgba Ours;
    REQUIRE(RenderColours::FlatColour(Name, &Ours));
    CHECK(Ours == FromScript);
    ++Checked;
  }
  CHECK(Checked == 8);

  Rgba Untouched{0.5f, 0.5f, 0.5f, 0.5f};
  CHECK_FALSE(RenderColours::FlatColour("GREY", &Untouched));
  CHECK(Untouched == Rgba{0.5f, 0.5f, 0.5f, 0.5f});
}

TEST_CASE("RenderColours - a unit is white to its owner, red while "
          "selected, and the arrow and path keep their shaders' colours") {
  CHECK(RenderColours::OwnedUnitColour("WHITE") == Rgba{1.f, 1.f, 1.f, 1.f});
  CHECK(RenderColours::OwnedUnitColour("RED_UNIT") ==
        Rgba{1.f, 0.f, 0.f, 1.f});
  CHECK(RenderColours::kFacingArrow == Rgba{1.f, 0.85f, 0.1f, 1.f});
  CHECK(RenderColours::kPathPreview == Rgba{0.1f, 0.1f, 0.8f, 1.f});
  CHECK(RenderColours::kForeignUnit == Rgba{0.2f, 0.04f, 0.04f, 1.f});
}
