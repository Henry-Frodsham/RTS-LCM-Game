// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>
#include <vector>

#include "engine/render/BgfxInclude.h"

// a program's two shaders, by name, compiled from shaders/*.sc by the build
// (msvc/Shaders.targets in Visual Studio, CMakeLists.txt elsewhere) into
// resources/shaders/<backend>/
struct ShaderProgramSource {
  std::string Vertex;
  std::string Fragment;
};

// a program as ShaderLibrary::Add numbered it
using ShaderProgramId = size_t;

// the shader programs the renderer draws with: whichever it has been given
class ShaderLibrary {
 public:
  // registers a program, for the next Load to load
  ShaderProgramId Add(ShaderProgramSource Source);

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

  // loads the added programs for Backend. needs bgfx running. false, and Error,
  // if any shader is missing or bgfx refuses one; whatever loaded is kept
  // and destroyed by Destroy
  bool Load(bgfx::RendererType::Enum Backend, std::string* Error);
  // invalid for one that isn't loaded, or was never added
  bgfx::ProgramHandle Get(ShaderProgramId Program) const;
  // the programs stay added, and can be loaded again
  void Destroy();

 private:
  struct Program {
    ShaderProgramSource Source;
    bgfx::ProgramHandle Handle = BGFX_INVALID_HANDLE;
  };
  std::vector<Program> Programs;
};
