// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

// whether Value is one of its enum's names. the compiler writes a named value
// into the function's signature as its name, and any other as a cast from a
// number, which starts with a bracket
template <auto Value>
constexpr bool IsNamedValue() {
#ifdef _MSC_VER
  constexpr std::string_view Signature = __FUNCSIG__;
  constexpr std::string_view Before = "IsNamedValue<";
#else
  constexpr std::string_view Signature = __PRETTY_FUNCTION__;
  constexpr std::string_view Before = "Value = ";
#endif
  return Signature[Signature.find(Before) + Before.size()] != '(';
}

template <typename Enum, uint32_t First, uint32_t... Offsets>
std::vector<Enum> NamedValuesFrom(
    std::integer_sequence<uint32_t, Offsets...>) {
  constexpr bool Named[] = {
      IsNamedValue<static_cast<Enum>(First + Offsets)>()...};
  std::vector<Enum> Found;
  for (std::size_t i = 0; i < sizeof...(Offsets); ++i) {
    if (Named[i]) {
      Found.push_back(static_cast<Enum>(First + static_cast<uint32_t>(i)));
    }
  }
  return Found;
}

// every error code in Enum, so a test can't miss one added later
template <typename Enum>
std::vector<Enum> AllCodes() {
  return NamedValuesFrom<Enum, 1000>(
      std::make_integer_sequence<uint32_t, 5000>());
}
