// Copyright (c) 2026 Henry Frodsham
#include "ShaderLibrary.h"

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

ShaderProgramSource ShaderLibrary::SourceOf(ShaderProgram Program) {
  switch (Program) {
    case ShaderProgram::Globe:
      return {"vs_colour", "fs_colour"};
    case ShaderProgram::Unit:
      return {"vs_unit", "fs_colour"};
    case ShaderProgram::OwnerOnly:
      return {"vs_position", "fs_owner_only"};
    case ShaderProgram::UiColour:
      return {"vs_colour", "fs_colour"};
    case ShaderProgram::UiText:
      return {"vs_text", "fs_text"};
    case ShaderProgram::Rml:
      return {"vs_rml", "fs_rml"};
    default:
      return {"", ""};
  }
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

std::array<bgfx::ProgramHandle, static_cast<size_t>(ShaderProgram::Count)>
ShaderLibrary::MakeInvalid() {
  std::array<bgfx::ProgramHandle, static_cast<size_t>(ShaderProgram::Count)>
      Handles;
  Handles.fill(BGFX_INVALID_HANDLE);
  return Handles;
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

  auto LoadShader = [&](const char* Name) -> bgfx::ShaderHandle {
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
      bgfx::setName(Shader, Name);
    }
    return Shader;
  };

  bool AllLoaded = true;
  for (size_t Index = 0; Index < Programs.size(); ++Index) {
    if (bgfx::isValid(Programs[Index])) {
      continue;
    }
    const ShaderProgramSource Source =
        SourceOf(static_cast<ShaderProgram>(Index));
    bgfx::ShaderHandle Vertex = LoadShader(Source.Vertex);
    bgfx::ShaderHandle Fragment = LoadShader(Source.Fragment);
    if (!bgfx::isValid(Vertex) || !bgfx::isValid(Fragment)) {
      if (bgfx::isValid(Vertex)) bgfx::destroy(Vertex);
      if (bgfx::isValid(Fragment)) bgfx::destroy(Fragment);
      AllLoaded = false;
      continue;
    }
    // the program owns its shaders from here, and destroys them with it
    Programs[Index] = bgfx::createProgram(Vertex, Fragment, true);
    if (!bgfx::isValid(Programs[Index])) {
      if (Error != nullptr) {
        *Error = std::string("bgfx could not link ") + Source.Vertex +
                 " with " + Source.Fragment;
      }
      AllLoaded = false;
    }
  }
  return AllLoaded;
}

bgfx::ProgramHandle ShaderLibrary::Get(ShaderProgram Program) const {
  const size_t Index = static_cast<size_t>(Program);
  if (Index >= Programs.size()) {
    return BGFX_INVALID_HANDLE;
  }
  return Programs[Index];
}

void ShaderLibrary::Destroy() {
  for (bgfx::ProgramHandle& Program : Programs) {
    if (bgfx::isValid(Program)) {
      bgfx::destroy(Program);
    }
    Program = BGFX_INVALID_HANDLE;
  }
}
