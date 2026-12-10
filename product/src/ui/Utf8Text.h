// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <algorithm>
#include <string>

// typed text is UTF-8, where a character may take several bytes: these count
// and cut it by character, so none is ever split

// characters in Text: every byte but a continuation byte starts one
inline size_t Utf8Length(const std::string& Text) {
  return static_cast<size_t>(
      std::count_if(Text.begin(), Text.end(), [](char C) {
        return (static_cast<unsigned char>(C) & 0xC0) != 0x80;
      }));
}

// Typed after Text, whole characters only, up to Longest characters in all
inline std::string Utf8AppendWithin(std::string Text, const std::string& Typed,
                                    size_t Longest) {
  size_t Count = Utf8Length(Text);
  for (size_t At = 0; At < Typed.size() && Count < Longest; ++Count) {
    size_t Length = 1;
    while (At + Length < Typed.size() &&
           (static_cast<unsigned char>(Typed[At + Length]) & 0xC0) == 0x80) {
      ++Length;
    }
    Text.append(Typed, At, Length);
    At += Length;
  }
  return Text;
}

// takes the last character away, however many bytes it takes
inline void Utf8EraseLast(std::string* Text) {
  while (!Text->empty()) {
    const unsigned char Last = static_cast<unsigned char>(Text->back());
    Text->pop_back();
    if ((Last & 0xC0) != 0x80) return;
  }
}
