// Copyright (c) 2026 Henry Frodsham
#include "DriveRunner.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <memory>
#include <numeric>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on
#endif

#include "Application.h"
#include "engine/core/PerfZones.h"
#include "engine/core/SampleStats.h"
#include "engine/input/PlayerNumbering.h"
#include "sim/Populate.h"
#include "sim/StateDump.h"
#include "sim/Treasury.h"

using nlohmann::json;

namespace {

const char* NameOf(AppState State) {
  switch (State) {
    case GAME:
      return "GAME";
    case MENU:
      return "MENU";
    case PAUSE:
      return "PAUSE";
    case MAIN_OPTION:
      return "MAIN_OPTION";
    case LOADING:
      return "LOADING";
    case LOBBY:
      return "LOBBY";
    case BROWSER:
      return "BROWSER";
  }
  return "?";
}

json Failure(const std::string& Why) { return {{"ok", false}, {"error", Why}}; }

double MemoryMb() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS Counters;
  if (GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters))) {
    return static_cast<double>(Counters.WorkingSetSize) / (1024.0 * 1024.0);
  }
#else
  std::ifstream Statm("/proc/self/statm");
  uint64_t Total = 0, Resident = 0;
  if (Statm >> Total >> Resident) {
    return static_cast<double>(Resident) * 4096.0 / (1024.0 * 1024.0);
  }
#endif
  return 0;
}

double Rounded(double Value) { return std::round(Value * 100000.0) / 100000.0; }

json StatsJson(const std::vector<double>& Values) {
  const SampleStats Stats = Summarise(Values);
  return {{"mean", Rounded(Stats.Mean)},
          {"p50", Rounded(Stats.P50)},
          {"p95", Rounded(Stats.P95)},
          {"p99", Rounded(Stats.P99)},
          {"max", Rounded(Stats.Max)}};
}

// "ctrl+shift+k" as the keys to hold, modifiers first
std::vector<SDL_Keycode> KeysNamed(const std::string& Text) {
  std::vector<SDL_Keycode> Codes;
  std::stringstream Parts(Text);
  std::string Part;
  while (std::getline(Parts, Part, '+')) {
    if (Part == "ctrl") Part = "Left Ctrl";
    if (Part == "shift") Part = "Left Shift";
    if (Part == "alt") Part = "Left Alt";
    const SDL_Keycode Code = SDL_GetKeyFromName(Part.c_str());
    if (Code == SDLK_UNKNOWN) return {};
    Codes.push_back(Code);
  }
  return Codes;
}

// the text of a panel's captions, for a reader who can't see it
void CollectCaptions(const OverlayModel& Model, const UiElement& Each,
                     std::string* Into, int Depth) {
  if (Depth > 4 || Into->size() > 90) return;
  if (Each.Kind == UiElementKind::Text && Each.Visible &&
      !Each.Caption.empty()) {
    if (!Into->empty()) *Into += " | ";
    *Into += Each.Caption;
  }
  for (const std::string& Child : Each.Children) {
    if (const UiElement* Found = Model.Find(Child)) {
      CollectCaptions(Model, *Found, Into, Depth + 1);
    }
  }
}
}  // namespace

DriveRunner::DriveRunner(Application* Owner, std::string Folder,
                         SDL_WindowID Window)
    : App(Owner),
      Dir(std::move(Folder)),
      Events(0, Window),
      CommandsPath(Dir + "/commands.jsonl"),
      ResultsPath(Dir + "/results.jsonl") {
  App->RenderSingleton.SetGpuTiming(true);
  std::filesystem::create_directories(Dir);
  // a fresh conversation: whatever an earlier run left is of no use
  std::ofstream(CommandsPath, std::ios::trunc).close();
  std::ofstream(ResultsPath, std::ios::trunc).close();
  json Ready = {{"ok", true}, {"ready", true}};
  Answer(Ready, Ready);
}

void DriveRunner::NoteTick(double Ms) {
  if (!Rec.On) return;
  const std::lock_guard<std::mutex> Guard(TickLock);
  TickMs.push_back(Ms);
}

void DriveRunner::Answer(const json& Cmd, json Result) {
  if (Cmd.contains("id")) Result["id"] = Cmd["id"];
  std::ofstream Out(ResultsPath, std::ios::app);
  Out << Result.dump() << "\n";
}

void DriveRunner::ReadNewCommands() {
  std::error_code Problem;
  const uint64_t Size = std::filesystem::file_size(CommandsPath, Problem);
  if (Problem || Size <= Consumed) return;
  std::ifstream In(CommandsPath, std::ios::binary);
  In.seekg(static_cast<std::streamoff>(Consumed));
  std::string Fresh(static_cast<size_t>(Size - Consumed), '\0');
  In.read(Fresh.data(), static_cast<std::streamsize>(Fresh.size()));
  Fresh.resize(static_cast<size_t>(In.gcount()));
  Consumed += Fresh.size();
  Partial += Fresh;
  size_t End = 0;
  while ((End = Partial.find('\n')) != std::string::npos) {
    const std::string Line = Partial.substr(0, End);
    Partial.erase(0, End + 1);
    if (Line.find_first_not_of(" \r\t") == std::string::npos) continue;
    json Cmd = json::parse(Line, nullptr, false);
    if (Cmd.is_discarded() || !Cmd.is_object() || !Cmd.contains("cmd")) {
      Answer({}, Failure("not a command: " + Line.substr(0, 80)));
      continue;
    }
    Queue.push_back(std::move(Cmd));
  }
}

void DriveRunner::WindowSize(int* Width, int* Height) const {
  SDL_GetWindowSizeInPixels(App->RenderSingleton.GetSDLWindow(), Width, Height);
}

void DriveRunner::Inject(const std::vector<SDL_Event>& Batch) {
  for (const SDL_Event& Event : Batch) App->Input.HandleEvent(Event);
}

bool DriveRunner::WorldReadable() const { return !App->TicksRun.valid(); }

void DriveRunner::Frame(double WholeFrameMs) {
  ++FrameCount;
  if (Rec.On && FrameCount > Rec.StartedAt + 1) {
    const RenderTimings& Timings = App->RenderSingleton.GetTimings();
    Rec.Frame.push_back(WholeFrameMs);
    Rec.Render.push_back(Timings.TotalMs);
    Rec.Queue.push_back(Timings.QueueMs);
    Rec.UiUpdate.push_back(Timings.UiUpdateMs);
    Rec.UiRender.push_back(Timings.UiRenderMs);
    Rec.Draws.push_back(Timings.UiDraws);
    // the card may finish no frame between two of these, or several
    const std::optional<GpuTimings> Gpu = App->RenderSingleton.GetGpuTimings();
    if (Gpu && Gpu->Frame != Rec.LastGpuFrame) {
      Rec.LastGpuFrame = Gpu->Frame;
      Rec.Gpu.push_back(Gpu->TotalMs());
      Rec.GpuScene.push_back(Gpu->SceneMs);
      Rec.GpuUi.push_back(Gpu->UiMs);
    }
  }
  if (!Current && Queue.empty()) ReadNewCommands();
  if (!Current && !Queue.empty()) {
    Current = Active{std::move(Queue.front()), 0,
                     std::chrono::steady_clock::now(), json::object()};
    Queue.pop_front();
  }
  if (!Current) return;
  std::optional<json> Result;
  try {
    Result = Run(&*Current);
  } catch (const std::exception& Problem) {
    Result = Failure(fmt::format("threw: {}", Problem.what()));
  }
  ++Current->Age;
  if (Result) {
    json Cmd = Current->Cmd;
    Current.reset();
    Answer(Cmd, std::move(*Result));
  }
}

std::optional<json> DriveRunner::Run(Active* Now) {
  const std::string Name = Now->Cmd["cmd"].get<std::string>();
  if (Name == "state") return DescribeState();
  if (Name == "ui") return ListUi(Now->Cmd);
  if (Name == "click") return Click(Now);
  if (Name == "key") return PressKey(Now);
  if (Name == "drag") return Drag(Now);
  if (Name == "wait") return Wait(Now);
  if (Name == "measure") return Measure(Now);
  if (Name == "new_game") return NewGame(Now);
  if (Name == "screenshot") return ScreenShot(Now);
  if (Name == "move" || Name == "wheel" || Name == "type") {
    if (Now->Age == 0) {
      const json& Cmd = Now->Cmd;
      if (Name == "move") {
        Inject({Events.MoveTo(Cmd.value("x", 0.f), Cmd.value("y", 0.f))});
      } else if (Name == "wheel") {
        Inject({Events.Wheel(Cmd.value("dy", 1.f))});
      } else {
        Inject({Events.Text(Cmd.value("text", std::string()))});
      }
    }
    if (Now->Age < 1) return std::nullopt;
    return json{{"ok", true}};
  }
  if (Name == "populate") {
    if (!WorldReadable()) return std::nullopt;
    return Populate(Now->Cmd);
  }
  if (Name == "order_move" || Name == "select") {
    if (!WorldReadable()) return std::nullopt;
    const int Player = Now->Cmd.value("player", kOfflineFirstPlayerId);
    if (Name == "select") {
      if (!QueueSelectCity(&App->WM, Player, Now->Cmd.value("index", 0))) {
        return Failure("no such city");
      }
      return json{{"ok", true}};
    }
    const int Ordered =
        QueueGroupMove(&App->WM, Player, Now->Cmd.value("count", 100000),
                       Now->Cmd.value("seed", 1));
    if (Ordered == 0) return Failure("no units to order");
    return json{{"ok", true}, {"ordered", Ordered}};
  }
  if (Name == "money") {
    if (!WorldReadable()) return std::nullopt;
    const int Player = Now->Cmd.value("player", kOfflineFirstPlayerId);
    AddMoney(&App->WM.GetRegistry(), Player, Now->Cmd.value("amount", 0));
    return json{{"ok", true}};
  }
  if (Name == "speed") {
    SpeedFactor = std::clamp(Now->Cmd.value("factor", 1.f), 0.f, 64.f);
    return json{{"ok", true}, {"speed", SpeedFactor}};
  }
  if (Name == "world") {
    if (!WorldReadable()) return std::nullopt;
    return DescribeWorld(Now->Cmd);
  }
  if (Name == "quit") {
    Quit = true;
    return json{{"ok", true}};
  }
  return Failure("unknown command " + Name);
}

json DriveRunner::DescribeState() {
  int Width = 0, Height = 0;
  WindowSize(&Width, &Height);
  const AppState Now = App->StateManager.GetStateFor(PrimaryStateOwner());
  const RenderTimings& Timings = App->RenderSingleton.GetTimings();
  return {{"ok", true},
          {"state", NameOf(Now)},
          {"frame", FrameCount},
          {"ticks", App->Watch ? App->Watch->Ticks() : 0},
          {"window", {Width, Height}},
          {"paused", App->Paused},
          {"speed", SpeedFactor},
          {"memory_mb", Rounded(MemoryMb())},
          {"last_render_ms", Rounded(Timings.TotalMs)},
          {"ticks_running", App->TicksRun.valid()}};
}

bool DriveRunner::PixelsOf(const std::string& Name, float* X, float* Y,
                           float* W, float* H) const {
  const OverlayController* Ui = App->RenderSingleton.GetOverlayController();
  if (Ui == nullptr) return false;
  const OverlayModel& Model = Ui->GetModel();
  const UiElement* Each = Model.Find(Name);
  if (Each == nullptr || !Each->Visible) return false;
  const UiOverlay* Overlay = Model.FindOverlay(Each->Overlay);
  if (Overlay == nullptr || !Overlay->Visible) return false;
  const UiBox Box = Model.DerivedBox(Name);
  int Width = 0, Height = 0;
  WindowSize(&Width, &Height);
  *X = Box.Left * static_cast<float>(Width);
  *Y = Box.Top * static_cast<float>(Height);
  *W = Box.Width * static_cast<float>(Width);
  *H = Box.Height * static_cast<float>(Height);
  return true;
}

json DriveRunner::ListUi(const json& Cmd) {
  const OverlayController* Ui = App->RenderSingleton.GetOverlayController();
  if (Ui == nullptr) return Failure("there is no UI yet");
  const OverlayModel& Model = Ui->GetModel();
  const std::string Filter = Cmd.value("filter", std::string());
  int Width = 0, Height = 0;
  WindowSize(&Width, &Height);
  json List = json::array();
  for (const std::string& OverlayName : Model.OverlayOrder()) {
    const UiOverlay* Overlay = Model.FindOverlay(OverlayName);
    if (Overlay == nullptr || !Overlay->Visible) continue;
    std::vector<std::string> Pending(Overlay->Elements.rbegin(),
                                     Overlay->Elements.rend());
    while (!Pending.empty()) {
      const UiElement* Each = Model.Find(Pending.back());
      Pending.pop_back();
      if (Each == nullptr || !Each->Visible) continue;
      for (auto It = Each->Children.rbegin(); It != Each->Children.rend();
           ++It) {
        Pending.push_back(*It);
      }
      const UiBox Box = Model.DerivedBox(Each->Name);
      if (Box.Width <= 0.f || Box.Height <= 0.f) continue;
      std::string Label =
          Each->Kind == UiElementKind::Text ? Each->Caption : "";
      if (Each->Kind == UiElementKind::Panel) {
        CollectCaptions(Model, *Each, &Label, 0);
      }
      if (!Filter.empty() && Each->Name.find(Filter) == std::string::npos &&
          Label.find(Filter) == std::string::npos) {
        continue;
      }
      List.push_back(
          {{"name", Each->Name},
           {"overlay", OverlayName},
           {"kind", Each->Kind == UiElementKind::Text ? "text" : "panel"},
           {"label", Label},
           {"box",
            {static_cast<int>(Box.Left * Width),
             static_cast<int>(Box.Top * Height),
             static_cast<int>(Box.Width * Width),
             static_cast<int>(Box.Height * Height)}}});
    }
  }
  return {{"ok", true}, {"count", List.size()}, {"elements", std::move(List)}};
}

std::optional<json> DriveRunner::Click(Active* Now) {
  const json& Cmd = Now->Cmd;
  if (Now->Age == 0) {
    float X = Cmd.value("x", 0.f), Y = Cmd.value("y", 0.f);
    if (Cmd.contains("element")) {
      float W = 0, H = 0;
      const std::string Element = Cmd["element"].get<std::string>();
      if (!PixelsOf(Element, &X, &Y, &W, &H)) {
        return Failure(Element + " isn't showing (use ui to see what is)");
      }
      X += W * 0.5f;
      Y += H * 0.5f;
    }
    Now->Memo["at"] = {X, Y};
    const bool Left = Cmd.value("button", std::string("left")) != "right";
    Inject(Events.ClickAt(X, Y, Left));
    return std::nullopt;
  }
  // a frame for the click to be acted on, and a second for the UI to react
  if (Now->Age < 2) return std::nullopt;
  return json{{"ok", true}, {"clicked", Now->Memo["at"]}};
}

void DriveRunner::Abandon(const Active& Cut) {
  const std::string Name = Cut.Cmd["cmd"].get<std::string>();
  if (Name == "key") {
    for (const SDL_Keycode Code :
         KeysNamed(Cut.Cmd.value("key", std::string()))) {
      Inject({Events.Key(Code, false)});
    }
  } else if (Name == "drag") {
    Inject({Events.Button(SDL_BUTTON_LEFT, false),
            Events.Button(SDL_BUTTON_RIGHT, false)});
  }
}

std::optional<json> DriveRunner::PressKey(Active* Now) {
  const json& Cmd = Now->Cmd;
  const std::vector<SDL_Keycode> Codes =
      KeysNamed(Cmd.value("key", std::string()));
  if (Codes.empty()) return Failure("no such key (SDL names: W, Escape, ...)");
  const int Held = std::max(Cmd.value("frames", 2), 1);
  if (Now->Age == 0) {
    for (const SDL_Keycode Code : Codes) Inject({Events.Key(Code, true)});
  } else if (Now->Age == Held) {
    for (auto It = Codes.rbegin(); It != Codes.rend(); ++It) {
      Inject({Events.Key(*It, false)});
    }
  } else if (Now->Age > Held + 1) {
    return json{{"ok", true}};
  }
  return std::nullopt;
}

std::optional<json> DriveRunner::Drag(Active* Now) {
  const json& Cmd = Now->Cmd;
  const int Steps = std::max(Cmd.value("frames", 20), 1);
  const bool Left = Cmd.value("button", std::string("left")) != "right";
  const Uint8 Which = Left ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;
  const std::vector<float> From = Cmd.value("from", std::vector<float>{0, 0});
  const std::vector<float> To = Cmd.value("to", std::vector<float>{0, 0});
  if (From.size() != 2 || To.size() != 2)
    return Failure("from and to are [x,y]");
  if (Now->Age == 0) {
    Inject({Events.MoveTo(From[0], From[1]), Events.Button(Which, true)});
  } else if (Now->Age <= Steps) {
    const float T = static_cast<float>(Now->Age) / static_cast<float>(Steps);
    Inject({Events.MoveTo(From[0] + (To[0] - From[0]) * T,
                          From[1] + (To[1] - From[1]) * T)});
  } else if (Now->Age == Steps + 1) {
    Inject({Events.Button(Which, false)});
  } else if (Now->Age > Steps + 2) {
    return json{{"ok", true}};
  }
  return std::nullopt;
}

std::optional<json> DriveRunner::Wait(Active* Now) {
  const json& Cmd = Now->Cmd;
  const double Seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - Now->Began)
                             .count();
  if (Cmd.contains("frames")) {
    if (Now->Age < Cmd["frames"].get<int>()) return std::nullopt;
    return json{{"ok", true}};
  }
  if (Cmd.contains("seconds")) {
    if (Seconds < Cmd["seconds"].get<double>()) return std::nullopt;
    return json{{"ok", true}};
  }
  const double Timeout = Cmd.value("timeout", 60.0);
  if (Seconds > Timeout) return Failure("timed out");
  if (Cmd.contains("state")) {
    const AppState Now = App->StateManager.GetStateFor(PrimaryStateOwner());
    if (Cmd["state"].get<std::string>() != NameOf(Now)) return std::nullopt;
    return json{{"ok", true}, {"waited_s", Rounded(Seconds)}};
  }
  float X = 0, Y = 0, W = 0, H = 0;
  if (Cmd.contains("element")) {
    if (!PixelsOf(Cmd["element"].get<std::string>(), &X, &Y, &W, &H)) {
      return std::nullopt;
    }
    return json{{"ok", true}, {"waited_s", Rounded(Seconds)}};
  }
  if (Cmd.contains("element_gone")) {
    if (PixelsOf(Cmd["element_gone"].get<std::string>(), &X, &Y, &W, &H)) {
      return std::nullopt;
    }
    return json{{"ok", true}, {"waited_s", Rounded(Seconds)}};
  }
  return Failure("wait needs frames, seconds, state, element or element_gone");
}

std::optional<json> DriveRunner::Measure(Active* Now) {
  const json& Cmd = Now->Cmd;
  if (Now->Age == 0) {
    Rec = Recording();
    Rec.On = true;
    Rec.StartedAt = FrameCount;
    Rec.StartMemoryMb = MemoryMb();
    Rec.StartTicks = App->Watch ? App->Watch->Ticks() : 0;
    {
      const std::lock_guard<std::mutex> Guard(TickLock);
      TickMs.clear();
    }
    perf::TakeSamples();
    perf::SetRecording(true);
    return std::nullopt;
  }
  const double Seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - Now->Began)
                             .count();
  // what is done while it records
  bool DuringDone = true;
  if (Cmd.contains("during")) {
    const json& List = Cmd["during"];
    const size_t Next = Now->Memo.value("next", size_t{0});
    if (!Now->Child && Next < List.size()) {
      Now->Child = std::make_unique<Active>();
      Now->Child->Cmd = List[Next];
      Now->Child->Began = std::chrono::steady_clock::now();
      Now->Memo["next"] = Next + 1;
    }
    if (Now->Child) {
      const std::optional<json> Result = Run(Now->Child.get());
      ++Now->Child->Age;
      if (Result) {
        if (!Result->value("ok", false)) Now->Memo["errors"].push_back(*Result);
        Now->Child.reset();
      }
    }
    DuringDone =
        !Now->Child && Now->Memo.value("next", size_t{0}) >= List.size();
  }
  bool Done = DuringDone;
  if (Cmd.contains("seconds")) {
    Done = Seconds >= Cmd["seconds"].get<double>();
  } else if (Cmd.contains("frames") || !Cmd.contains("during")) {
    Done = Now->Age > Cmd.value("frames", 300);
  }
  if (!Done) return std::nullopt;
  if (Now->Child) {
    Abandon(*Now->Child);
    Now->Child.reset();
  }

  perf::SetRecording(false);
  const std::vector<PerfSample> Zones = perf::TakeSamples();
  Rec.On = false;
  std::vector<double> Ticks;
  {
    const std::lock_guard<std::mutex> Guard(TickLock);
    Ticks = std::move(TickMs);
    TickMs.clear();
  }
  const double Frames =
      static_cast<double>(std::max<size_t>(Rec.Frame.size(), 1));
  json Table = json::array();
  for (const PerfSample& Sample : Zones) {
    if (Table.size() >= Cmd.value("zones", 60)) break;
    Table.push_back(
        {{"zone", Sample.Name},
         {"ms_total", Rounded(Sample.TotalMs)},
         {"ms_per_frame", Rounded(Sample.TotalMs / Frames)},
         {"calls", Sample.Calls},
         {"ms_per_call",
          Rounded(Sample.TotalMs / std::max<int64_t>(Sample.Calls, 1))},
         {"ms_max", Rounded(Sample.MaxMs)}});
  }
  const double TickTotal = std::accumulate(Ticks.begin(), Ticks.end(), 0.0);
  return json{
      {"ok", true},
      {"label", Cmd.value("label", std::string())},
      {"during_errors", Now->Memo.value("errors", json::array())},
      {"seconds", Rounded(Seconds)},
      {"frames", Rec.Frame.size()},
      {"fps", Rounded(Frames / std::max(Seconds, 1e-6))},
      {"frame_ms", StatsJson(Rec.Frame)},
      {"render_ms", StatsJson(Rec.Render)},
      {"render_queue_ms", StatsJson(Rec.Queue)},
      {"ui_update_ms", StatsJson(Rec.UiUpdate)},
      {"ui_render_ms", StatsJson(Rec.UiRender)},
      {"ui_draws", StatsJson(Rec.Draws)},
      {"gpu_frames", Rec.Gpu.size()},
      {"gpu_ms", StatsJson(Rec.Gpu)},
      {"gpu_scene_ms", StatsJson(Rec.GpuScene)},
      {"gpu_ui_ms", StatsJson(Rec.GpuUi)},
      {"tick_ms", StatsJson(Ticks)},
      {"ticks", Ticks.size()},
      {"tick_ms_per_second", Rounded(TickTotal / std::max(Seconds, 1e-6))},
      {"memory_mb", {Rounded(Rec.StartMemoryMb), Rounded(MemoryMb())}},
      {"zones", std::move(Table)}};
}

// what the game draws, read back from the GPU, to a PNG in the drive folder
std::optional<json> DriveRunner::ScreenShot(Active* Now) {
  const std::string Name = Now->Cmd.value("file", std::string("shot.png"));
  const std::filesystem::path Path =
      std::filesystem::absolute(std::filesystem::path(Dir) / Name);
  if (Now->Age == 0) {
    std::error_code Ignored;
    std::filesystem::remove(Path, Ignored);
    App->RenderSingleton.RequestScreenShot(Path.string());
    return std::nullopt;
  }
  std::error_code Problem;
  const auto Size = std::filesystem::file_size(Path, Problem);
  // written by bgfx's thread, so it is whole once its size stops growing
  if (!Problem && Size > 0 && Size == Now->Memo.value("size", uintmax_t{0})) {
    return json{{"ok", true}, {"path", Path.string()}};
  }
  if (!Problem) Now->Memo["size"] = Size;
  if (Now->Age > 600) return Failure("no screenshot was written");
  return std::nullopt;
}

std::optional<json> DriveRunner::NewGame(Active* Now) {
  const AppState State = App->StateManager.GetStateFor(PrimaryStateOwner());
  const int Seats = Now->Cmd.value("seats", 1);
  if (Now->Age == 0) {
    if (State != AppState::MENU)
      return Failure("new_game starts from the menu");
    if (Seats < 1 || Seats > kSeatsPerPeer)
      return Failure("seats is 1 to " + std::to_string(kSeatsPerPeer));
    App->AppQueue->Enqueue(OpenLobbyEvent{NetOptions::Role::Offline});
    Now->Memo["phase"] = 1;
    return std::nullopt;
  }
  const int Phase = Now->Memo["phase"].get<int>();
  if (Phase == 1 && State == AppState::LOBBY && Now->Age > 5) {
    if (static_cast<int>(App->Input.GetRoster().Seats().size()) >= Seats) {
      App->FuzzPadSet.PressA(false);
      SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
      App->AppQueue->Enqueue(StartGameEvent{});
      Now->Memo["phase"] = 2;
    } else if (!Now->Memo.contains("pads")) {
      // SDL gives pads' input only to a window with focus, which this one
      // never has
      SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
      App->FuzzPadSet.Plug(Seats - 1);
      Now->Memo["pads"] = Now->Age;
    } else if (Now->Age == Now->Memo["pads"].get<int>() + 5) {
      App->FuzzPadSet.PressA(true);
    }
  } else if (Phase == 2 && State == AppState::GAME) {
    Now->Memo["phase"] = 3;
    Now->Memo["settled"] = Now->Age;
  } else if (Phase == 3 && Now->Age > Now->Memo["settled"].get<int>() + 30) {
    const double Seconds = std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - Now->Began)
                               .count();
    return json{{"ok", true}, {"load_s", Rounded(Seconds)}};
  }
  if (std::chrono::steady_clock::now() - Now->Began >
      std::chrono::seconds(120)) {
    return Failure("the game didn't start in two minutes");
  }
  return std::nullopt;
}

json DriveRunner::Populate(const json& Cmd) {
  const int Player = Cmd.value("player", kOfflineFirstPlayerId);
  const int Queued = QueuePopulation(
      &App->WM, Player, Cmd.value("blueprint", std::string("unit")),
      Cmd.value("count", 100), Cmd.value("seed", 1), Cmd.value("cluster", 0.f));
  if (Queued == 0)
    return Failure("nothing queued: no globe yet or no such blueprint");
  return {{"ok", true}, {"queued", Queued}};
}

json DriveRunner::DescribeWorld(const json& Cmd) {
  json State = DumpSimulation(App->WM.GetRegistry(),
                              App->Watch ? App->Watch->Ticks() : 0);
  if (Cmd.value("full", false)) return {{"ok", true}, {"world", State}};
  return {{"ok", true},
          {"tick", State["tick"]},
          {"hash", State["hash"]},
          {"counts", State["counts"]},
          {"money", State["money"]},
          {"roads", State.value("roads", json(0))}};
}
