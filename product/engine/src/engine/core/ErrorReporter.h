// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "engine/core/ErrorManifest.h"

// writes errors to the log. an error is written as soon as it is reported, on
// the thread that reports it, so there is no queue to drain and nothing waits
// a frame to be seen. writes from different threads are kept whole by a lock
// shared by every reporter
//
// a reporter only logs. something that needs to act on an error (InputListener
// creating a device for an id it doesnt know) does it itself, in the same
// function, rather than having the reporter call it back later
class ErrorReporter {
 public:
  // a derived error (e.g DeadDeviceIdError) is logged as the Error it holds
  void Report(const Error& ErrorToReport) const;
};
