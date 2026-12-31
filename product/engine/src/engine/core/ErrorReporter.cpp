// Copyright (c) 2025 Henry Frodsham
#include "engine/core/ErrorReporter.h"

#include <iostream>
#include <mutex>
#include <string>
#define BRIGHT_RED "\033[91m"
#define WHITE "\033[97m"
#define ORANGE "\033[38;5;208m"
#define YELLOW "\033[93m"
#define LIGHT_RED "\033[91m"
#define RESET "\033[0m"

namespace {
// errors are reported from the main, world, input and instance threads at the
// same time, and std::cout only keeps single writes whole, not a line built
// from several
std::mutex LogMutex;
}  // namespace

void ErrorReporter::Report(const Error& ErrorToReport) const {
  std::string LogColour = "";
  std::string CallCode = "";

  switch (ErrorToReport.Level) {
    case ErrorLevel::TRACE:
      LogColour = WHITE;
      CallCode = "TRACE";
      break;
    case ErrorLevel::DEBUG:
      LogColour = WHITE;
      CallCode = "DEBUG";
      break;
    case ErrorLevel::INFO:
      LogColour = YELLOW;
      CallCode = "INFO";
      break;
    case ErrorLevel::WARNING:
      LogColour = ORANGE;
      CallCode = "WARNING";
      break;
    case ErrorLevel::ERR:
      LogColour = LIGHT_RED;
      CallCode = "ERROR";
      break;
    case ErrorLevel::FATAL:
      LogColour = BRIGHT_RED;
      CallCode = "FATAL";
      break;
    default:
      LogColour = WHITE;
      CallCode = "UNKNOWN";
      break;
  }

  std::lock_guard<std::mutex> Lock(LogMutex);
  std::cout << LogColour << "[" << CallCode << " "
            << uint32_t(ErrorToReport.Code) << "]" << RESET << " At "
            << ErrorToReport.Origin
            << ", Severity: " << uint16_t(ErrorToReport.Level)
            << " Details: " << ErrorToReport.Message << std::endl;
}
