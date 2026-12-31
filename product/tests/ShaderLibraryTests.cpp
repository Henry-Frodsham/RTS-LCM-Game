// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>
#include <vector>

#include "engine/render/BgfxDevice.h"
#include "engine/render/RenderColours.h"
#include "engine/render/ShaderLibrary.h"
#include "render/SceneColours.h"

// the bgfx shaders and the colours that replaced Ogre's material scripts.
// these check the build compiled every shader, that bgfx takes them and
// links each program with the uniforms the renderer sets, and that the
// colours are the ones the materials held

namespace {
// every program the game draws with
const std::vector<ShaderProgramSource>& AllPrograms() {
  static const std::vector<ShaderProgramSource> All = {
      {"vs_globe", "fs_colour"},
      {"vs_unit", "fs_colour"},
      {"vs_position", "fs_owner_only"},
      {"vs_rml", "fs_rml"}};
  return All;
}

// where the build put this platform's shaders: Direct3D 11's on Windows,
// OpenGL's elsewhere
std::filesystem::path Native() {
  return ShaderLibrary::Directory(ShaderLibrary::NativeBackend());
}

// bgfx running on its backend that draws nothing, which still reads every
// shader it is given. if RenderSystem has started bgfx on its window
// already, an earlier test having made it, this shares that instead
struct NoopBgfx {
  bool Running = false;
  NoopBgfx() {
    bgfx::Init Init;
    Init.type = bgfx::RendererType::Noop;
    Init.resolution.width = 64;
    Init.resolution.height = 64;
    Running = BgfxDevice::Acquire(Init);
  }
  ~NoopBgfx() {
    if (Running) {
      BgfxDevice::Release();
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

TEST_CASE("ShaderLibrary - every program's shaders were compiled for this "
          "platform's backend") {
  REQUIRE_FALSE(Native().empty());
  CHECK(ShaderLibrary::Directory(bgfx::RendererType::Vulkan).empty());

  for (const ShaderProgramSource& Source : AllPrograms()) {
    for (const std::string& Name : {Source.Vertex, Source.Fragment}) {
      CAPTURE(Name);
      std::string Why;
      const std::vector<unsigned char> Bytes =
          ShaderLibrary::ReadBinary(Native(), Name, &Why);
      REQUIRE_MESSAGE(Bytes.size() > 4, Why);
      // bgfx's header: VSH or FSH, then the format's version
      const char Kind = Name[0] == 'v' ? 'V' : 'F';
      CHECK(Bytes[0] == Kind);
      CHECK_EQ(Bytes[1], 'S');
      CHECK_EQ(Bytes[2], 'H');
    }
  }

  std::string Why;
  CHECK(ShaderLibrary::ReadBinary(Native(), "vs_missing", &Why).empty());
  CHECK(Why.find("vs_missing.bin") != std::string::npos);
}

TEST_CASE("ShaderLibrary - bgfx takes every shader, sees the uniforms the "
          "renderer sets, and links every program") {
  NoopBgfx Bgfx;
  REQUIRE(Bgfx.Running);

  auto Load = [](const char* Name) {
    std::vector<unsigned char> Bytes =
        ShaderLibrary::ReadBinary(Native(), Name, nullptr);
    return bgfx::createShader(
        bgfx::copy(Bytes.data(), static_cast<uint32_t>(Bytes.size())));
  };
  struct Expected {
    const char* Name;
    std::string Uniforms;
  };
  // u_modelViewProj is bgfx's own, set from the view and transform
  const Expected Shaders[] = {
      {"vs_unit", "u_owner"},
      {"fs_owner_only", "u_colour u_owner"},
      {"fs_colour", ""},
      {"fs_rml", "s_texture"},
  };
  for (const Expected& Shader : Shaders) {
    CAPTURE(std::string(Shader.Name));
    bgfx::ShaderHandle Handle = Load(Shader.Name);
    REQUIRE(bgfx::isValid(Handle));
    CHECK(UniformNames(Handle) == Shader.Uniforms);
    bgfx::destroy(Handle);
  }

  ShaderLibrary Library;
  std::vector<ShaderProgramId> Added;
  for (const ShaderProgramSource& Source : AllPrograms()) {
    Added.push_back(Library.Add(Source));
  }
  std::string Why;
  CHECK_MESSAGE(Library.Load(ShaderLibrary::NativeBackend(), &Why), Why);
  for (const ShaderProgramId Program : Added) {
    CHECK(bgfx::isValid(Library.Get(Program)));
  }
  Library.Destroy();
  CHECK_FALSE(bgfx::isValid(Library.Get(Added[1])));

  // a backend with nothing compiled for it is refused by name
  CHECK_FALSE(Library.Load(bgfx::RendererType::Vulkan, &Why));
  CHECK(Why.find("Vulkan") != std::string::npos);
}

TEST_CASE("RenderColours - each UI colour is the one its material script "
          "held") {
  // each script's colour_op_ex source1 src_manual src_current, as the files
  // in resources/simple/mat had them before they went with Ogre
  struct Script {
    const char* Name;
    Rgba Colour;
  };
  const Script Scripts[] = {
      {"BLACK", {0.f, 0.f, 0.f, 1.f}},  {"BLUE", {0.f, 0.f, 1.f, 1.f}},
      {"GREEN", {0.f, 1.f, 0.f, 1.f}},  {"LIGHT_BLUE", {0.f, 1.f, 1.f, 1.f}},
      {"ORANGE", {1.f, 0.5f, 0.f, 1.f}}, {"PURPLE", {1.f, 0.f, 1.f, 1.f}},
      {"RED", {1.f, 0.f, 0.f, 1.f}},    {"YELLOW", {0.1f, 0.1f, 0.8f, 1.f}}};
  for (const Script& From : Scripts) {
    CAPTURE(From.Name);
    Rgba Ours;
    REQUIRE(RenderColours::FlatColour(From.Name, &Ours));
    CHECK(Ours == From.Colour);
  }

  Rgba Untouched{0.5f, 0.5f, 0.5f, 0.5f};
  CHECK_FALSE(RenderColours::FlatColour("GREY", &Untouched));
  CHECK(Untouched == Rgba{0.5f, 0.5f, 0.5f, 0.5f});
}

TEST_CASE("RenderColours - a unit is white to its owner, red while "
          "selected, and the arrow and path keep their shaders' colours") {
  CHECK(SceneColours::OwnedUnitColour("WHITE") == Rgba{1.f, 1.f, 1.f, 1.f});
  CHECK(SceneColours::OwnedUnitColour("RED_UNIT") ==
        Rgba{1.f, 0.f, 0.f, 1.f});
  CHECK(SceneColours::kFacingArrow == Rgba{1.f, 0.85f, 0.1f, 1.f});
  CHECK(SceneColours::kPathPreview == Rgba{0.1f, 0.1f, 0.8f, 1.f});
  CHECK(SceneColours::kForeignUnit == Rgba{0.2f, 0.04f, 0.04f, 1.f});
}

TEST_CASE("BgfxDevice - the first user starts bgfx, a second shares it, and "
         "only the last to release ends it") {
  // RenderSystem may hold bgfx already, if an earlier test made it. then it
  // must still be running after these two users are done
  const bool HeldBefore = BgfxDevice::IsRunning();
  bgfx::Init Init;
  Init.type = bgfx::RendererType::Noop;
  Init.resolution.width = 64;
  Init.resolution.height = 64;

  REQUIRE(BgfxDevice::Acquire(Init));
  REQUIRE(BgfxDevice::Acquire(Init));
  CHECK(BgfxDevice::IsRunning());

  BgfxDevice::Release();
  CHECK(BgfxDevice::IsRunning());
  BgfxDevice::Release();
  CHECK(BgfxDevice::IsRunning() == HeldBefore);
}

TEST_CASE("BgfxDevice - releasing with nobody using it does nothing") {
  if (BgfxDevice::IsRunning()) {
    return;  // somebody holds it; releasing for them would end it under them
  }
  BgfxDevice::Release();
  CHECK_FALSE(BgfxDevice::IsRunning());

  // and it still starts afterwards, the count not having gone below zero
  bgfx::Init Init;
  Init.type = bgfx::RendererType::Noop;
  REQUIRE(BgfxDevice::Acquire(Init));
  BgfxDevice::Release();
  CHECK_FALSE(BgfxDevice::IsRunning());
}

TEST_CASE("ShaderLibrary - a missing shader file, a backend with no shaders "
         "and a program past the end all fail plainly") {
  std::string Error;
  CHECK(ShaderLibrary::ReadBinary(Native(), "no_such_shader", &Error).empty());
  CHECK(Error.find("no_such_shader.bin") != std::string::npos);
  // a null Error is allowed
  CHECK(ShaderLibrary::ReadBinary(Native(), "no_such_shader", nullptr).empty());

  CHECK(ShaderLibrary::Directory(bgfx::RendererType::Vulkan).empty());

  ShaderLibrary Library;
  const ShaderProgramId Globe = Library.Add({"vs_globe", "fs_colour"});
  CHECK_FALSE(bgfx::isValid(Library.Get(Globe + 1)));
  // nothing loaded yet
  CHECK_FALSE(bgfx::isValid(Library.Get(Globe)));

  NoopBgfx Device;
  REQUIRE(Device.Running);
  Error.clear();
  CHECK_FALSE(Library.Load(bgfx::RendererType::Vulkan, &Error));
  CHECK(Error.find("no shaders are compiled for") != std::string::npos);
  CHECK_FALSE(bgfx::isValid(Library.Get(Globe)));
  Library.Destroy();
}

TEST_CASE("ShaderLibrary - a program whose shader is missing is left out, and "
          "the rest still load") {
  NoopBgfx Device;
  REQUIRE(Device.Running);
  ShaderLibrary Library;
  const ShaderProgramId Broken = Library.Add({"vs_unit", "fs_missing"});
  const ShaderProgramId Whole = Library.Add({"vs_unit", "fs_colour"});
  std::string Why;
  CHECK_FALSE(Library.Load(ShaderLibrary::NativeBackend(), &Why));
  CHECK(Why.find("fs_missing") != std::string::npos);
  CHECK_FALSE(bgfx::isValid(Library.Get(Broken)));
  CHECK(bgfx::isValid(Library.Get(Whole)));

  // one added after a load is loaded by the next
  const ShaderProgramId Late = Library.Add({"vs_rml", "fs_rml"});
  CHECK_FALSE(bgfx::isValid(Library.Get(Late)));
  Library.Load(ShaderLibrary::NativeBackend(), nullptr);
  CHECK(bgfx::isValid(Library.Get(Late)));
  Library.Destroy();
}
