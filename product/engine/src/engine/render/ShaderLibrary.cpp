// Copyright (c) 2026 Henry Frodsham
#include "engine/render/ShaderLibrary.h"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

ShaderProgramId ShaderLibrary::Add(ShaderProgramSource Source) {
  Programs.push_back({std::move(Source)});
  return Programs.size() - 1;
}

bgfx::RendererType::Enum ShaderLibrary::NativeBackend() {
#ifdef _WIN32
  return bgfx::RendererType::Direct3D11;
#else
  return bgfx::RendererType::OpenGL;
#endif
}

std::filesystem::path ShaderLibrary::Directory(
    bgfx::RendererType::Enum Backend) {
  const std::filesystem::path Root =
      std::filesystem::current_path() / "resources" / "shaders";
  switch (Backend) {
    case bgfx::RendererType::Direct3D11:
      return Root / "dx11";
    case bgfx::RendererType::OpenGL:
      return Root / "glsl";
    default:
      return {};
  }
}

std::vector<unsigned char> ShaderLibrary::ReadBinary(
    const std::filesystem::path& Directory, const std::string& Name,
    std::string* Error) {
  const std::filesystem::path File = Directory / (Name + ".bin");
  std::ifstream In(File, std::ios::binary);
  std::vector<unsigned char> Bytes((std::istreambuf_iterator<char>(In)),
                                   std::istreambuf_iterator<char>());
  if (Bytes.empty() && Error != nullptr) {
    *Error = File.string() + " is missing or empty";
  }
  return Bytes;
}

bool ShaderLibrary::Load(bgfx::RendererType::Enum Backend,
                         std::string* Error) {
  const std::filesystem::path Dir = Directory(Backend);
  if (Dir.empty()) {
    if (Error != nullptr) {
      *Error = std::string("no shaders are compiled for ") +
               bgfx::getRendererName(Backend);
    }
    return false;
  }

  auto LoadShader = [&](const std::string& Name) -> bgfx::ShaderHandle {
    std::vector<unsigned char> Bytes = ReadBinary(Dir, Name, Error);
    if (Bytes.empty()) {
      return BGFX_INVALID_HANDLE;
    }
    // bgfx reads the copy later, on its own schedule
    const bgfx::Memory* Copy =
        bgfx::copy(Bytes.data(), static_cast<uint32_t>(Bytes.size()));
    bgfx::ShaderHandle Shader = bgfx::createShader(Copy);
    if (!bgfx::isValid(Shader) && Error != nullptr) {
      *Error = std::string("bgfx refused the shader ") + Name;
    }
    if (bgfx::isValid(Shader)) {
      bgfx::setName(Shader, Name.c_str());
    }
    return Shader;
  };

  bool AllLoaded = true;
  for (auto& [Source, Handle] : Programs) {
    if (bgfx::isValid(Handle)) {
      continue;
    }
    bgfx::ShaderHandle Vertex = LoadShader(Source.Vertex);
    bgfx::ShaderHandle Fragment = LoadShader(Source.Fragment);
    if (!bgfx::isValid(Vertex) || !bgfx::isValid(Fragment)) {
      if (bgfx::isValid(Vertex)) bgfx::destroy(Vertex);
      if (bgfx::isValid(Fragment)) bgfx::destroy(Fragment);
      AllLoaded = false;
      continue;
    }
    // the program owns its shaders from here, and destroys them with it
    Handle = bgfx::createProgram(Vertex, Fragment, true);
    if (!bgfx::isValid(Handle)) {
      if (Error != nullptr) {
        *Error = "bgfx could not link " + Source.Vertex + " with " +
                 Source.Fragment;
      }
      AllLoaded = false;
    }
  }
  return AllLoaded;
}

bgfx::ProgramHandle ShaderLibrary::Get(ShaderProgramId Program) const {
  if (Program >= Programs.size()) {
    return BGFX_INVALID_HANDLE;
  }
  return Programs[Program].Handle;
}

void ShaderLibrary::Destroy() {
  for (Program& Each : Programs) {
    if (bgfx::isValid(Each.Handle)) {
      bgfx::destroy(Each.Handle);
    }
    Each.Handle = BGFX_INVALID_HANDLE;
  }
}
