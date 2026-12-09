// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>
#include <vector>

#include "BgfxInclude.h"

// the shader programs the renderer draws with, compiled from shaders/*.sc by
// the build (shaders/shaders.targets in Visual Studio, CMakeLists.txt
// elsewhere) into resources/shaders/<backend>/.
//
//   Globe      vs_colour + fs_colour      the globe's vertex colours
//   Unit       vs_unit + fs_colour        units and cities, instanced
//   OwnerOnly  vs_position + fs_owner_only  facing arrows and path previews
//   UiColour   vs_colour + fs_colour      the UI's flat quads
//   UiText     vs_text + fs_text          the UI's text
//   Rml        vs_rml + fs_rml            RmlUi's geometry (RmlUiBackend.h)
enum class ShaderProgram {
  Globe, Unit, OwnerOnly, UiColour, UiText, Rml, Count };

struct ShaderProgramSource {
  const char* Vertex;
  const char* Fragment;
};

class ShaderLibrary {
 public:
  static ShaderProgramSource SourceOf(ShaderProgram Program);

  // the backend this platform draws with, and so the one its build compiles
  // the shaders for: Direct3D 11 on Windows, OpenGL everywhere else
  static bgfx::RendererType::Enum NativeBackend();

  // where a backend's compiled shaders are, or empty for a backend nothing
  // is compiled for: Direct3D 11's in dx11, OpenGL's in glsl
  static std::filesystem::path Directory(bgfx::RendererType::Enum Backend);

  // reads a compiled shader from Directory, or an empty vector and Error
  static std::vector<unsigned char> ReadBinary(
      const std::filesystem::path& Directory, const std::string& Name,
      std::string* Error);

  // loads every program for Backend. needs bgfx running. false, and Error,
  // if any shader is missing or bgfx refuses one; whatever loaded is kept
  // and destroyed by Destroy
  bool Load(bgfx::RendererType::Enum Backend, std::string* Error);
  bgfx::ProgramHandle Get(ShaderProgram Program) const;
  void Destroy();

 private:
  std::array<bgfx::ProgramHandle, static_cast<size_t>(ShaderProgram::Count)>
      Programs = MakeInvalid();

  static std::array<bgfx::ProgramHandle,
                    static_cast<size_t>(ShaderProgram::Count)>
  MakeInvalid();
};
