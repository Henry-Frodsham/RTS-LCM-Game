// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ErrorReporter.h"

namespace {
// points std::cout at a string for as long as it lives
class CapturedCout {
 public:
  CapturedCout() : Previous(std::cout.rdbuf(Captured.rdbuf())) {}
  ~CapturedCout() { std::cout.rdbuf(Previous); }

  std::string Text() const { return Captured.str(); }

 private:
  std::ostringstream Captured;
  std::streambuf* Previous;
};

std::vector<std::string> Lines(const std::string& Text) {
  std::vector<std::string> Result;
  std::istringstream Stream(Text);
  std::string Line;
  while (std::getline(Stream, Line)) {
    Result.push_back(Line);
  }
  return Result;
}
}  // namespace

TEST_CASE("ErrorReporter - an error is logged as soon as it is reported") {
  CapturedCout Out;
  ErrorReporter Reporter;

  Reporter.Report(ErrorDetail::CreateError(ErrorCode::WORLD_TICK_FAILED,
                                           "logged without a dispatch"));

  const std::string Text = Out.Text();
  CHECK(Text.find("4029") != std::string::npos);
  CHECK(Text.find("logged without a dispatch") != std::string::npos);
}

TEST_CASE("ErrorReporter - a derived error is logged as the error it holds") {
  CapturedCout Out;
  ErrorReporter Reporter;

  Reporter.Report(DeadDeviceIdError(nullptr, 7, "unrecognised device id 7"));

  const std::vector<std::string> Logged = Lines(Out.Text());
  REQUIRE(Logged.size() == 1);
  CHECK(Logged[0].find(std::to_string(ErrorCode::SDL_DEAD_DEVICE_ID)) !=
        std::string::npos);
  CHECK(Logged[0].find("unrecognised device id 7") != std::string::npos);
}

TEST_CASE("ErrorReporter - reports from several threads each stay one line") {
  constexpr int Threads = 8;
  constexpr int ReportsEach = 200;

  CapturedCout Out;
  {
    std::vector<std::thread> Reporting;
    for (int T = 0; T < Threads; T++) {
      Reporting.emplace_back([T] {
        // a reporter per thread, as every class holds its own, all writing
        // to the same log
        ErrorReporter Reporter;
        for (int R = 0; R < ReportsEach; R++) {
          Reporter.Report(ErrorDetail::CreateError(
              ErrorCode::UNRECOGNISED, "thread " + std::to_string(T) +
                                           " report " + std::to_string(R)));
        }
      });
    }
    for (std::thread& Thread : Reporting) {
      Thread.join();
    }
  }

  const std::vector<std::string> Logged = Lines(Out.Text());
  REQUIRE(Logged.size() == Threads * ReportsEach);
  for (const std::string& Line : Logged) {
    // a line that two writes had cut into would hold two codes, or end
    // part-way through its message
    CHECK(Line.find("5999") == Line.rfind("5999"));
    CHECK(Line.find(" report ") != std::string::npos);
  }
}
