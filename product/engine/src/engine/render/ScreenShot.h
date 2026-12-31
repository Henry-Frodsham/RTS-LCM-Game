// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdarg>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/render/BgfxInclude.h"

// Rgba, Width x Height pixels (4 bytes each, rows top down), as a PNG
// at Path. the pixels are stored, not compressed: a screenshot is for a
// reader or a comparison, and nothing here needs a compression library.
// false if the file can't be written
bool WritePng(const std::string& Path, uint32_t Width, uint32_t Height,
              const std::vector<uint8_t>& Rgba);

// what bgfx calls back for: its errors, and a frame asked for with
// bgfx::requestScreenShot, which this writes to the path it was asked for as
// a PNG (on bgfx's render thread). what the game draws is read back from the
// GPU by bgfx, never from the desktop, so it shows nothing else on the screen
class ScreenShotSink : public bgfx::CallbackI {
 public:
  void fatal(const char* FilePath, uint16_t Line, bgfx::Fatal::Enum Code,
             const char* Text) override;
  void traceVargs(const char*, uint16_t, const char*, va_list) override {}
  void profilerBegin(const char*, uint32_t, const char*, uint16_t) override {}
  void profilerBeginLiteral(const char*, uint32_t, const char*,
                            uint16_t) override {}
  void profilerEnd() override {}
  uint32_t cacheReadSize(uint64_t) override { return 0; }
  bool cacheRead(uint64_t, void*, uint32_t) override { return false; }
  void cacheWrite(uint64_t, const void*, uint32_t) override {}
  void screenShot(const char* FilePath, uint32_t Width, uint32_t Height,
                  uint32_t Pitch, const void* Data, uint32_t Size,
                  bool FlipY) override;
  void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum,
                    bool) override {}
  void captureEnd() override {}
  void captureFrame(const void*, uint32_t) override {}
};
