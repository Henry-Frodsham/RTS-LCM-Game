// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <type_traits>
#include <vector>

// values as bytes, for the wire. every value is written little endian and
// every float as its bits, so what is read is exactly what was written on any
// machine of the same float format

// appends to Bytes
class ByteWriter {
 public:
  explicit ByteWriter(std::vector<uint8_t>* Bytes) : Out(Bytes) {}

  template <typename T>
  void Bits(T Value) {
    static_assert(std::is_trivially_copyable_v<T>);
    uint8_t Raw[sizeof(T)];
    std::memcpy(Raw, &Value, sizeof(T));
    // little endian whatever the machine
    if constexpr (std::endian::native == std::endian::big) {
      std::reverse(std::begin(Raw), std::end(Raw));
    }
    Out->insert(Out->end(), std::begin(Raw), std::end(Raw));
  }
  // a length, for ByteReader::Count
  void Count(size_t Items) { Bits(static_cast<uint32_t>(Items)); }
  void Text(const std::string& S) {
    Count(S.size());
    Out->insert(Out->end(), S.begin(), S.end());
  }
  void Bytes(const std::vector<uint8_t>& Block) {
    Count(Block.size());
    Out->insert(Out->end(), Block.begin(), Block.end());
  }

 private:
  std::vector<uint8_t>* Out;
};

// reads in step with ByteWriter. once a read runs past the end every later
// read gives zero and Ok() is false
class ByteReader {
 public:
  explicit ByteReader(const std::vector<uint8_t>& Bytes, size_t Offset = 0)
      : In(Bytes), At(Offset) {}

  template <typename T>
  T Bits() {
    T Value{};
    if (!Ok() || Left() < sizeof(T)) {
      Failed = true;
      return Value;
    }
    uint8_t Raw[sizeof(T)];
    std::memcpy(Raw, In.data() + At, sizeof(T));
    if constexpr (std::endian::native == std::endian::big) {
      std::reverse(std::begin(Raw), std::end(Raw));
    }
    std::memcpy(&Value, Raw, sizeof(T));
    At += sizeof(T);
    return Value;
  }
  // the length of a list whose items are at least ItemBytes each. one longer
  // than what is left could hold can't be real, and fails
  uint32_t Count(size_t ItemBytes) {
    const uint32_t Items = Bits<uint32_t>();
    if (!Ok() || Left() / ItemBytes < Items) {
      Failed = true;
      return 0;
    }
    return Items;
  }
  std::string Text() { return Block<std::string>(); }
  std::vector<uint8_t> Bytes() { return Block<std::vector<uint8_t>>(); }

  bool Ok() const { return !Failed; }
  size_t Offset() const { return At; }

 private:
  const std::vector<uint8_t>& In;
  size_t At;
  bool Failed = false;

  size_t Left() const { return In.size() - At; }
  template <typename T>
  T Block() {
    const uint32_t Size = Count(1);
    const auto From = In.begin() + At;
    At += Size;
    return T(From, From + Size);
  }
};
