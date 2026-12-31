// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "engine/ui/UITextEntry.h"

// a text entry only digits can be typed into, holding a whole number from 0
// to kLargest. empty reads as 0, and a larger number set is kLargest.
// LabelText is drawn above it, as a slider's is
class UINumberEntry : public UITextEntry {
 public:
  UINumberEntry(std::string EntryName, std::string LabelText,
                std::vector<float> Position, float Width,
                InputDevice* DeviceToRespondTo, EventQueue* QueueForCallback,
                int ThreadId, uint32_t Initial = 0);

  uint32_t GetNumber() const;
  void SetNumber(uint32_t Number);

  static constexpr uint32_t kLargest = 999999999;
  static constexpr size_t kDigits = 9;
};
