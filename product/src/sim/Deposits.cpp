// Copyright (c) 2026 Henry Frodsham
#include "sim/Deposits.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace {
using Json = nlohmann::json;

constexpr std::array<std::pair<const char*, BiomeType>, 7> kBiomeNames = {{
    {"Ocean", BiomeType::Ocean},
    {"Plains", BiomeType::Plains},
    {"Forest", BiomeType::Forest},
    {"Desert", BiomeType::Desert},
    {"Tundra", BiomeType::Tundra},
    {"Mountain", BiomeType::Mountain},
    {"Ice", BiomeType::Ice},
}};

// the share of its own colour the poorest ground keeps, and of the ground's
// where there is nothing to find
constexpr float kPoorestLight = 0.12f;
constexpr float kBarrenLight = 0.3f;

bool Fail(std::string* Error, std::string Why) {
  if (Error != nullptr) *Error = std::move(Why);
  return false;
}

bool ReadDeposit(const Json& Entry, const std::string& Where, DepositSpec* Out,
                 std::string* Error) {
  if (!Entry.is_object()) return Fail(Error, Where + " is not an object");
  const auto Text = [&](const char* Key, std::string* Into) {
    const auto Found = Entry.find(Key);
    if (Found == Entry.end() || !Found->is_string() ||
        Found->get<std::string>().empty()) {
      return Fail(Error, Where + " needs a \"" + Key + "\" of text");
    }
    *Into = Found->get<std::string>();
    return true;
  };
  if (!Text("key", &Out->Key) || !Text("label", &Out->Label)) return false;

  const auto Colour = Entry.find("colour");
  if (Colour == Entry.end() || !Colour->is_array() || Colour->size() != 3) {
    return Fail(Error, Where + " needs a \"colour\" of three numbers");
  }
  for (std::size_t i = 0; i < 3; ++i) {
    const Json& Channel = (*Colour)[i];
    if (!Channel.is_number() || Channel.get<float>() < 0.f ||
        Channel.get<float>() > 1.f) {
      return Fail(Error, Where + "'s \"colour\" is not 0 to 1 each");
    }
    Out->Colour[i] = Channel.get<float>();
  }

  const auto Biomes = Entry.find("biomes");
  if (Biomes == Entry.end() || !Biomes->is_array() || Biomes->empty()) {
    return Fail(Error, Where + " needs a list of \"biomes\"");
  }
  for (const Json& Name : *Biomes) {
    const auto Known = std::find_if(
        kBiomeNames.begin(), kBiomeNames.end(), [&Name](const auto& Pair) {
          return Name.is_string() && Name.get<std::string>() == Pair.first;
        });
    if (Known == kBiomeNames.end()) {
      return Fail(Error, Where + " names a biome there is none of");
    }
    Out->Biomes |= BiomeBit(Known->second);
  }

  const auto Number = [&](const char* Key, auto* Into) {
    const auto Found = Entry.find(Key);
    if (Found == Entry.end()) return true;
    if (!Found->is_number()) {
      return Fail(Error, Where + "'s \"" + Key + "\" is not a number");
    }
    *Into = Found->get<std::remove_pointer_t<decltype(Into)>>();
    return true;
  };
  if (!Number("frequency", &Out->Frequency) || !Number("poor", &Out->Poor) ||
      !Number("rich", &Out->Rich)) {
    return false;
  }
  if (!(Out->Frequency > 0.f)) {
    return Fail(Error, Where + "'s \"frequency\" must be above zero");
  }
  if (Out->Poor < 0 || Out->Poor > kNeutralRichness ||
      Out->Rich < kNeutralRichness || Out->Rich > kMaxRichness) {
    return Fail(Error, Where + "'s \"poor\" or \"rich\" is out of range");
  }
  return true;
}
}  // namespace

std::optional<std::vector<DepositSpec>> ParseDeposits(const std::string& Text,
                                                      std::string* Error) {
  const Json Root = Json::parse(Text, nullptr, false);
  if (Root.is_discarded() || !Root.is_array()) {
    Fail(Error, "the deposits are not a JSON list");
    return std::nullopt;
  }
  std::vector<DepositSpec> Deposits;
  for (const Json& Entry : Root) {
    DepositSpec Spec;
    if (!ReadDeposit(Entry, "deposit " + std::to_string(Deposits.size()), &Spec,
                     Error)) {
      return std::nullopt;
    }
    if (FindDeposit(Deposits, Spec.Key) >= 0) {
      Fail(Error, "two deposits are called \"" + Spec.Key + "\"");
      return std::nullopt;
    }
    Deposits.push_back(std::move(Spec));
  }
  return Deposits;
}

std::optional<std::vector<DepositSpec>> LoadDeposits(
    const std::filesystem::path& File, std::string* Error) {
  std::ifstream In(File, std::ios::binary);
  if (!In) {
    Fail(Error, File.string() + " could not be opened");
    return std::nullopt;
  }
  const std::string Text((std::istreambuf_iterator<char>(In)),
                         std::istreambuf_iterator<char>());
  std::string Why;
  auto Deposits = ParseDeposits(Text, &Why);
  if (!Deposits) Fail(Error, File.string() + ": " + Why);
  return Deposits;
}

std::filesystem::path DefaultDepositsPath() {
  return std::filesystem::current_path() / "resources" / "globe" /
         "deposits.json";
}

int32_t FindDeposit(const std::vector<DepositSpec>& Deposits,
                    const std::string& Key) {
  for (std::size_t i = 0; i < Deposits.size(); ++i) {
    if (Deposits[i].Key == Key) return static_cast<int32_t>(i);
  }
  return -1;
}

LensColour LensColourFor(const DepositSpec& Deposit, uint8_t Richness,
                         const LensColour& Base) {
  if (Richness == kNoDeposit) {
    return {Base.r * kBarrenLight, Base.g * kBarrenLight,
            Base.b * kBarrenLight};
  }
  // a deposit that never varies is all at its best
  const float Span = static_cast<float>(Deposit.Rich - Deposit.Poor);
  const float Rank =
      Span <= 0.f
          ? 1.f
          : std::clamp((static_cast<float>(Richness) -
                        static_cast<float>(Deposit.Poor)) / Span,
                       0.f, 1.f);
  const float Light = kPoorestLight + (1.f - kPoorestLight) * Rank;
  return {Deposit.Colour[0] * Light, Deposit.Colour[1] * Light,
          Deposit.Colour[2] * Light};
}
