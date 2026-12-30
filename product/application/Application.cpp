// Copyright (c) 2025 Henry Frodsham
#include "Application.h"

#include <fmt/format.h>

#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <tracy/Tracy.hpp>

#include "core/ConfigManager.h"
#include "core/FramePacer.h"
#include "core/PerfZones.h"
#include "input/PlayerNumbering.h"
#include "net/LobbySeats.h"
#include "render/SceneSetup.h"
#include "render/WorldScene.h"
#include "ui/UiDump.h"

namespace {
// where hosts answer LAN browsers, as the NetSettings config says
uint16_t ConfiguredDiscoveryPort(ConfigManager* Net) {
  return static_cast<uint16_t>(
      Net->GetValueOrDefault<unsigned int>("DiscoveryPort"));
}
}  // namespace

namespace {
// a sweep's game runs this much faster than the clock, so a few minutes of
// it see what an hour of play would
constexpr float kFuzzSpeed = 6.f;
}  // namespace

// in the order the members are declared, which is the order they are built
Application::Application(const NetOptions& Net)
    : Appbus(std::make_unique<EventBus>()),
      AppQueue(std::make_unique<EventQueue>(Appbus.get())),
      Workers(std::thread::hardware_concurrency()),
      RenderSingleton(RenderSystem::GetInstance()),
      Input(InputListener(InitAndGetWindow(RenderSingleton))),
      WM(RenderSingleton.GetScene()->LinksForSimulation()),
      Instances(&UpdateAndReturn(), WM.CompFactory.get(), Appbus.get(),
                AppQueue.get(), &Workers),
      StartupNet(Net),
      Menu(AppQueue.get()),
      Loading(AppQueue.get()),
      Game(AppQueue.get()),
      Pause(AppQueue.get(), nullptr, PrimaryStateOwner()),
      Options(AppQueue.get()),
      Lobby(AppQueue.get()),
      Browse(AppQueue.get()) {
  // the globe is built after the simulation exists. the render side sends
  // it to the simulation's inbox once it is, rather than the world thread
  // reading it from the render side
  RenderSingleton.GetScene()->SendGlobeTo(WM.CompFactory->LinkInbox.get());
  Watch = std::make_unique<StateWatch>(Net.WatchPath, Net.WatchEvery);
  MaxFps = Net.MaxFps;
  if (!Net.DrivePath.empty()) {
    Drive = std::make_unique<DriveRunner>(
        this, Net.DrivePath, SDL_GetWindowID(RenderSingleton.GetSDLWindow()));
  }
  if (Net.FuzzSeed) {
    const auto Seed = static_cast<uint64_t>(*Net.FuzzSeed);
    Fuzz = std::make_unique<FuzzInput>(
        Seed, SDL_GetWindowID(RenderSingleton.GetSDLWindow()));
    FuzzSim = std::make_unique<FuzzOrders>(Seed);
    FuzzEnd = std::chrono::steady_clock::now() +
              (Net.FuzzSeconds > 0 ? std::chrono::seconds(Net.FuzzSeconds)
                                   : std::chrono::hours(24 * 365));
    // a frame that takes this long is a hang. the debugger, if the sweep is
    // run under one (tools/sweep.py), stops here with every thread's stack
    Watchdog = std::make_unique<FrameWatchdog>(
        std::chrono::seconds(60), []() {
          fmt::print(stderr, "WATCHDOG: the main loop has stopped\n");
#ifdef _MSC_VER
          __debugbreak();
#else
          std::abort();
#endif
        });
  }
}

// the window is made another size now and then, and minimised and brought
// back, as a player's is
void Application::FuzzWindow() {
  SDL_Window* Window = RenderSingleton.GetSDLWindow();
  if (FuzzMinimisedFor > 0) {
    if (--FuzzMinimisedFor == 0) SDL_RestoreWindow(Window);
    return;
  }
  const uint32_t Pick = Fuzz->Roll(1500);
  if (Pick == 0) {
    FuzzMinimisedFor = 20 + static_cast<int>(Fuzz->Roll(200));
    SDL_MinimizeWindow(Window);
  } else if (Pick == 1) {
    SDL_SetWindowSize(Window, 16 + static_cast<int>(Fuzz->Roll(2400)),
                      16 + static_cast<int>(Fuzz->Roll(1400)));
  }
}

// a click on something the UI is showing, so its windows and buttons are
// reached far oftener than random clicks would find them
void Application::FuzzPressUi(int Width, int Height) {
  const OverlayController* Ui = RenderSingleton.GetOverlayController();
  if (Ui == nullptr) return;
  const OverlayModel& Model = Ui->GetModel();
  std::vector<UiBox> Shown;
  std::vector<std::string> Names;
  for (const std::string& Name : Model.OverlayOrder()) {
    const UiOverlay* Overlay = Model.FindOverlay(Name);
    if (Overlay == nullptr || !Overlay->Visible) continue;
    std::vector<std::string> Pending = Overlay->Elements;
    while (!Pending.empty()) {
      const UiElement* Each = Model.Find(Pending.back());
      Pending.pop_back();
      if (Each == nullptr || !Each->Visible) continue;
      Pending.insert(Pending.end(), Each->Children.begin(),
                     Each->Children.end());
      const UiBox Box = Model.DerivedBox(Each->Name);
      if (Each->Kind == UiElementKind::Panel && Box.Width > 0.f &&
          Box.Height > 0.f) {
        Shown.push_back(Box);
        Names.push_back(Each->Name);
      }
    }
  }
  if (Shown.empty()) return;
  const uint32_t Chosen = Fuzz->Roll(static_cast<uint32_t>(Shown.size()));
  const UiBox& Pick = Shown[Chosen];
  ++FuzzPressed[Names[Chosen]];
  const float W = static_cast<float>(Width);
  const float H = static_cast<float>(Height);
  for (const SDL_Event& Event :
       Fuzz->ClickAt((Pick.Left + Pick.Width * 0.5f) * W,
                     (Pick.Top + Pick.Height * 0.5f) * H, Fuzz->Roll(8) != 0)) {
    Input.HandleEvent(Event);
  }
}

bool Application::FuzzOver() const {
  return Fuzz && std::chrono::steady_clock::now() >= FuzzEnd;
}

// the sweep walks the game's screens by its own events (the menu's play, the
// lobby's start) and plays the game itself with random input, for a random
// while, then goes back to the menu to do it all again. the options and
// browser pages are left alone, so a run can't change config files or open
// a port, and a page it reaches by chance is left after a while
void Application::FuzzFrame() {
  const AppState Now = StateManager.GetStateFor(PrimaryStateOwner());
  if (Now != FuzzState) {
    FuzzState = Now;
    FuzzStateFrames = 0;
    fmt::print(stderr, "FUZZ: state {} at tick {}\n", static_cast<int>(Now),
               FuzzTicks.load());
    // enough to see a game through, 30 s to 4 min at 60 frames a second
    FuzzGameFrames = 1800 + static_cast<int>(Fuzz->Roll(12600));
    for (const SDL_Event& Event : Fuzz->ReleaseAll()) Input.HandleEvent(Event);
    if (FuzzMinimisedFor > 0) {
      FuzzMinimisedFor = 0;
      SDL_RestoreWindow(RenderSingleton.GetSDLWindow());
    }
  }
  ++FuzzStateFrames;
  constexpr int kSettle = 30;
  constexpr int kLeaveAfter = 600;
  // pads are plugged in for the lobby, press A to take seats, and are
  // unplugged at the menu
  if (Now == AppState::LOBBY && FuzzStateFrames == 1) {
    FuzzPadSet.Plug(static_cast<int>(Fuzz->Roll(4)));
  }
  if (Now == AppState::LOBBY && FuzzStateFrames == 10) FuzzPadSet.PressA(true);
  if (Now == AppState::LOBBY && FuzzStateFrames == 14) FuzzPadSet.PressA(false);
  if (Now == AppState::MENU && FuzzStateFrames == 1) FuzzPadSet.UnplugAll();
  switch (Now) {
    case AppState::MENU:
      if (FuzzStateFrames == kSettle) {
        // now and then the options page first, which writes config files and
        // sends the news of them to every thread
        if (Fuzz->Roll(3) == 0) {
          AppQueue->Enqueue(
              ChangeStateEvent{AppState::MAIN_OPTION, PrimaryStateOwner()});
        } else {
          AppQueue->Enqueue(OpenLobbyEvent{NetOptions::Role::Offline});
        }
      }
      break;
    case AppState::LOBBY:
      if (FuzzStateFrames == kSettle) AppQueue->Enqueue(StartGameEvent{});
      break;
    case AppState::GAME:
    case AppState::PAUSE: {
      int Width = 0;
      int Height = 0;
      SDL_GetWindowSize(RenderSingleton.GetSDLWindow(), &Width, &Height);
      for (const SDL_Event& Event : Fuzz->Frame(Width, Height)) {
        Input.HandleEvent(Event);
      }
      if (Fuzz->Roll(4) == 0) FuzzPressUi(Width, Height);
      FuzzWindow();
      // the pads are played, now and then pulled out, and put back and
      // pressed to take their seat again
      if (Fuzz->Roll(2) == 0) FuzzPadSet.Play(Fuzz->Dice());
      if (Fuzz->Roll(1500) == 0 && FuzzPadSet.Count() > 0) {
        FuzzPadSet.Unplug(
            Fuzz->Roll(static_cast<uint32_t>(FuzzPadSet.Count())));
      }
      if (Fuzz->Roll(1000) == 0) {
        FuzzPadSet.Plug(FuzzPadSet.Count() + 1);
        FuzzPadsHeld = 4;
        FuzzPadSet.PressA(true);
      } else if (FuzzPadsHeld > 0 && --FuzzPadsHeld == 0) {
        FuzzPadSet.PressA(false);
      }
      if (FuzzStateFrames > FuzzGameFrames) {
        AppQueue->Enqueue(ChangeStateEvent{AppState::MENU});
      }
      break;
    }
    case AppState::LOADING:
      break;
    default: {
      // the options page and the like: pressed at random for a while. only
      // from the options page, as the menu's host and join would open a port
      int Width = 0;
      int Height = 0;
      SDL_GetWindowSize(RenderSingleton.GetSDLWindow(), &Width, &Height);
      if (Now == AppState::MAIN_OPTION && FuzzStateFrames % 5 == 0) {
        FuzzPressUi(Width, Height);
      }
      if (FuzzStateFrames == kLeaveAfter) {
        AppQueue->Enqueue(ChangeStateEvent{AppState::MENU});
      }
      break;
    }
  }
}

std::vector<BaseState*> Application::AllStates() {
  return {&Menu, &Loading, &Game, &Pause, &Options, &Lobby, &Browse};
}

// initialises game into the correct state, by default the game starts at the
// menu so MENU state
void Application::Start() {
  Init();
  Loop();
}

// initialise the app and its states
bool Application::Init() {
  Appbus->Subscribe<ChangeStateEvent>(
      std::bind(&ApplicationStateManager::ChangeApplicationState, &StateManager,
                std::placeholders::_1));
  Appbus->Subscribe<ConfigAppliedEvent>(std::bind(
      &Application::BroadcastConfigChange, this, std::placeholders::_1));

  Appbus->Subscribe<ChangeStateEvent>(
      std::bind(&Application::OnChangeState, this, std::placeholders::_1));
  Appbus->Subscribe<OpenLobbyEvent>(
      std::bind(&Application::OnOpenLobby, this, std::placeholders::_1));
  Appbus->Subscribe<StartGameEvent>(
      [this](const StartGameEvent&) { OnStartGame(); });
  Appbus->Subscribe<LobbyRosterEvent>([this](const LobbyRosterEvent& Event) {
    if (Session) {
      OnlineSeats = Event.Seats;
    }
  });
  Appbus->Subscribe<LobbyTermsEvent>([this](const LobbyTermsEvent& Event) {
    if (!Session || Hosting) {
      return;
    }
    if (const auto Terms = DecodeGlobeTerms(Event.Terms)) {
      Lobby.ShowTerms(*Terms);
    } else {
      ErrorReporter().Report(ErrorDetail::CreateError(
          ErrorCode::NET_BAD_MESSAGE, "the host's globe settings"));
    }
  });
  Appbus->Subscribe<LobbyStatusEvent>(
      std::bind(&Application::OnLobbyStatus, this, std::placeholders::_1));
  Appbus->Subscribe<SeatsWantedEvent>(
      [this](const SeatsWantedEvent&) { OnSeatsWanted(); });
  Appbus->Subscribe<MatchStartedEvent>(
      std::bind(&Application::OnMatchStarted, this, std::placeholders::_1));
  Appbus->Subscribe<LobbyEndedEvent>(
      std::bind(&Application::OnLobbyEnded, this, std::placeholders::_1));
  Appbus->Subscribe<LanGamesEvent>([this](const LanGamesEvent& Event) {
    if (Lan) {
      LanGames = Event.Games;
      Browse.ShowGames(LanGames);
    }
  });
  Appbus->Subscribe<JoinLanGameEvent>(
      std::bind(&Application::OnJoinLanGame, this, std::placeholders::_1));
  Appbus->Subscribe<PauseActionCommand>(
      std::bind(&Application::OnPauseRequest, this, std::placeholders::_1));

  for (BaseState* State : AllStates()) {
    RegisterState(State);
  }

  if (StartupNet.Mode != NetOptions::Role::Offline) {
    OpenLobby(StartupNet);
  }
  return false;
}

void Application::OpenLobby(const NetOptions& Net) {
  // the last session lets go of its port before a new one is opened, and the
  // match reading its queues goes first, once no tick is using it
  CollectTicks(true);
  Match.reset();
  Session.reset();
  AppQueue->Enqueue(ChangeStateEvent{AppState::LOBBY});
  Hosting = Net.Mode == NetOptions::Role::Host;
  MachinesIn = 1;
  OnlineSeats.clear();
  SentSeats.clear();
  SentTerms.reset();
  Lobby.SetRole(Hosting ? LobbyState::Role::Host : LobbyState::Role::Guest);
  if (Hosting) {
    // listed in LAN browsers under the NetSettings config's name
    ErrorReporter Reporter;
    ConfigManager Config("NetSettings", &Reporter);
    const LanAdvert Advert{kLanGame,
                           Config.GetValueOrDefault<std::string>("LobbyName"),
                           ConfiguredDiscoveryPort(&Config)};
    Session =
        NetSession::Listen(Net.Port, Net.Machines, AppQueue.get(), Advert);
  } else {
    Session = NetSession::Join(Net.Address, Net.Port, AppQueue.get());
    if (Session) {
      Lobby.ShowStatus(fmt::format("joining {}:{}", Net.Address, Net.Port));
    }
  }
  if (!Session) {
    Lobby.ShowStatus("the match couldn't be set up: see the console");
  }
}

// the menu's buttons: the rest of the options are the NetSettings config's
void Application::OnOpenLobby(const OpenLobbyEvent& Event) {
  if (Event.Mode == NetOptions::Role::Offline) {
    CollectTicks(true);
    Match.reset();
    Session.reset();
    Hosting = false;
    Lobby.SetRole(LobbyState::Role::Local);
    Lobby.ShowStatus("");
    AppQueue->Enqueue(ChangeStateEvent{AppState::LOBBY});
    return;
  }
  ErrorReporter Reporter;
  ConfigManager Net("NetSettings", &Reporter);
  NetOptions Options;
  Options.Mode = Event.Mode;
  Options.Address = Net.GetValueOrDefault<std::string>("HostAddress");
  Options.Port =
      static_cast<uint16_t>(Net.GetValueOrDefault<unsigned int>("Port"));
  Options.Machines =
      static_cast<int>(Net.GetValueOrDefault<unsigned int>("Machines"));
  OpenLobby(Options);
}

// offline the game starts now. online the host's start asks every machine
// for its seats, and the game starts once they have all answered
void Application::OnStartGame() {
  if (!Session) {
    AppQueue->Enqueue(ChangeStateEvent{AppState::LOADING});
  } else if (Hosting && MachinesIn < 2) {
    Lobby.ShowStatus("nobody has joined yet");
  } else if (Hosting) {
    Session->Outgoing()->Enqueue(StartMatchRequestEvent{});
  }
}

void Application::ShowLobbySeats() {
  if (StateManager.GetStateFor(PrimaryStateOwner()) != AppState::LOBBY) {
    return;
  }
  if (!Session) {
    Lobby.ShowSeats(LobbySeatLines(LobbySeatsOf(Input.GetRoster(), 0), false));
    return;
  }
  SendLobbyChanges();
  Lobby.ShowSeats(LobbySeatLines(OnlineSeats, true));
}

void Application::SendLobbyChanges() {
  if (Input.GetRoster().IsClosed()) {
    return;  // the match is starting
  }
  const std::vector<LobbySeat> Seats = LobbySeatsOf(Input.GetRoster(), 0);
  if (Seats != SentSeats) {
    SentSeats = Seats;
    Session->Outgoing()->Enqueue(LocalSeatsEvent{Seats});
  }
  if (!Hosting) {
    return;
  }
  const GlobeTerms Terms = Lobby.CurrentTerms();
  if (SentTerms != Terms) {
    SentTerms = Terms;
    Session->Outgoing()->Enqueue(LobbyTermsEvent{EncodeGlobeTerms(Terms)});
  }
}

void Application::OnLobbyStatus(const LobbyStatusEvent& Event) {
  if (!Session) {
    return;
  }
  MachinesIn = Event.Joined;
  const std::string Where =
      Hosting ? fmt::format("hosting on port {}: ", Session->Port()) : "";
  Lobby.ShowStatus(fmt::format("{}{} of up to {} machines are in", Where,
                               Event.Joined, Event.Machines));
}

void Application::OnSeatsWanted() {
  if (!Session) {
    return;
  }
  Lobby.ShowStatus("starting the match");
  // the host's globe settings are the match's: a guest's are ignored
  ErrorReporter Reporter;
  ConfigManager Globe("GlobeSettings", &Reporter);
  SeatsEvent Reply;
  Reply.Seats = Input.CloseSeats();
  GlobeTerms Terms;
  Terms.Seed = Globe.GetValueOrDefault<unsigned int>("CreationSeed");
  Terms.Subdivisions =
      Globe.GetValueOrDefault<unsigned int>("NumSubdivisions");
  Terms.Radius = Globe.GetValueOrDefault<float>("PlanetRadius");
  Reply.Terms = EncodeGlobeTerms(Terms);
  Session->Outgoing()->Enqueue(std::move(Reply));
}

void Application::OnMatchStarted(const MatchStartedEvent& Event) {
  if (!Session) {
    return;
  }
  // without the host's globe this machine would be out of step from the start
  const std::optional<GlobeTerms> Terms =
      DecodeGlobeTerms(Event.Match.GameTerms);
  if (!Terms) {
    ErrorReporter().Report(ErrorDetail::CreateError(
        ErrorCode::NET_BAD_MESSAGE, "the match's globe settings"));
    OnLobbyEnded({"the host's globe settings couldn't be read"});
    return;
  }
  Instances.AssignPlayerIds(Event.Match.FirstPlayerId);
  CollectTicks(true);
  Match = std::make_unique<NetMatch>(Event.Match, Session->Incoming(),
                                     Session->Outgoing());
  RenderSingleton.GetScene()->GetGlobeInterface()->FixSettings(
      Terms->Seed, Terms->Subdivisions, Terms->Radius);
  AppQueue->Enqueue(ChangeStateEvent{AppState::LOADING});
}

void Application::OnLobbyEnded(const LobbyEndedEvent& Event) {
  if (!Session) {
    return;
  }
  CollectTicks(true);
  Session.reset();
  Lobby.ShowStatus(Event.Why);
}

// the pause button toggles between the game and its pause menu, and does
// nothing anywhere else. both ways are everyone's
void Application::OnPauseRequest(const PauseActionCommand& Cmd) {
  const AppState Current = StateManager.GetStateFor(Cmd.Context.ThreadId);
  if (Current == AppState::GAME) {
    AppQueue->Enqueue(ChangeStateEvent{AppState::PAUSE});
  } else if (Current == AppState::PAUSE) {
    AppQueue->Enqueue(ChangeStateEvent{AppState::GAME});
  }
}

void Application::FollowBrowser() {
  if (StateManager.GetStateFor(PrimaryStateOwner()) != AppState::BROWSER) {
    Lan.reset();
    LanGames.clear();
    return;
  }
  if (Lan) {
    return;
  }
  ErrorReporter Reporter;
  ConfigManager Net("NetSettings", &Reporter);
  Lan = LanBrowser::Start(AppQueue.get(), kLanGame,
                          ConfiguredDiscoveryPort(&Net));
  Browse.ShowSearching(Lan ? "looking for games on this network"
                           : "can't look for games here: join by address");
}

// the row's game as last listed. a host gone since is found not to answer
void Application::OnJoinLanGame(const JoinLanGameEvent& Event) {
  if (!Lan || Event.Row >= LanGames.size()) {
    return;
  }
  const LanGame& Chosen = LanGames[Event.Row];
  NetOptions Options;
  Options.Mode = NetOptions::Role::Join;
  Options.Address = Chosen.Address;
  Options.Port = Chosen.Host.Port;
  OpenLobby(Options);
}

void Application::OnChangeState(const ChangeStateEvent& Event) {
  if (Event.Owner == StateOwnerAll) {
    Paused = Event.NewState == AppState::PAUSE;
  }
  FollowBrowser();
  for (const auto& Instance : Instances.GetInstances()) {
    SendGameplayActive(Instance.get());
  }
  if (Event.Owner == StateOwnerAll && Event.NewState == AppState::LOBBY) {
    Input.OpenSeats();
  }
  // back to the menu from a lobby or a match is leaving it: the other
  // machines see this one go, and carry on. lobby events still queued from
  // the session are ignored once it has gone
  if (Event.Owner == StateOwnerAll && Event.NewState == AppState::MENU) {
    CollectTicks(true);
    Match.reset();
    Session.reset();
    Input.ShutSeats();
  }
  // and whatever was played is gone, whether or not there was any: each
  // instance forgets its player's part in it, and the simulation the world
  if (Event.NewState == AppState::MENU && Event.Owner == StateOwnerAll) {
    for (const auto& Instance : Instances.GetInstances()) {
      Instance->LocalQueue->Enqueue(ClearPlayerEvent{});
    }
    Instances.ForgetPlayerIds();
    WM.CompFactory->LinkInbox->Enqueue(ClearWorldEvent{});
  }
  if (Event.NewState != AppState::LOADING) {
    return;
  }
  Input.CloseSeats();
  // online, the match has given them out already, and this does nothing
  Instances.AssignPlayerIds(kOfflineFirstPlayerId);
}

void Application::SendGameplayActive(GameInstance* Instance) {
  Instance->LocalQueue->Enqueue(GameplayActiveEvent{
      StateManager.GetStateFor(Instance->InstanceNumber) == AppState::GAME});
}

// states start with their UI hidden, so a state is entered here through the
// same path as every later transition rather than being trusted to show itself
void Application::RegisterState(BaseState* State) {
  StateManager.RegisterState(State);
  Appbus->Subscribe<ChangeStateEvent>(
      std::bind(&BaseState::OnChangeState, State, std::placeholders::_1));
  State->Init();
  State->OnChangeState(
      ChangeStateEvent{StateManager.GetStateFor(State->GetOwner()),
                       State->GetOwner()});
}

// an options page has written a config file, and the things that read it are
// spread across the main thread and every instance thread. neither is safe
// to call into from here, so both are handed the news through the queue they
// already drain on their own thread - the render queue inside RenderFrame and
// each instance's LocalQueue inside its Run. the overseer is on this thread,
// so it is called directly and does the forwarding to its instances
//
// every subscriber is told about every file. a reader knows which config is
// its own far better than this does, and filtering here would mean this
// function had to be edited every time something new started reading a config
void Application::BroadcastConfigChange(ConfigAppliedEvent Event) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(Event);
  Instances.ForwardConfigChange(Event);
}

// give every controller instance its own menu and options pages. the keyboard
// and mouse instance is left on the main menu, since it is the one that starts
// the game, so it is the only one whose menu offers play instead of ready
void Application::SyncInstanceStates() {
  for (const auto& Instance : Instances.GetInstances()) {
    if (InstancesWithPages.count(Instance->InstanceNumber) > 0) {
      continue;
    }
    InstancesWithPages.insert(Instance->InstanceNumber);
    SendGameplayActive(Instance.get());

    if (Instance->InstanceNumber == PrimaryStateOwner() ||
        Instance->InstanceDevice == nullptr ||
        Instance->InstanceDevice->InputType != InputDeviceType::CONTROLLER) {
      continue;
    }

    InstanceMenus.push_back(std::make_unique<InstanceMenuState>(
        AppQueue.get(), Instance->InstanceDevice, Instance->InstanceNumber));
    RegisterState(InstanceMenus.back().get());

    InstanceOptions.push_back(std::make_unique<InstanceOptionState>(
        AppQueue.get(), Instance->InstanceDevice, Instance->InstanceNumber));
    RegisterState(InstanceOptions.back().get());

    InstancePauses.push_back(std::make_unique<PauseState>(
        AppQueue.get(), Instance->InstanceDevice, Instance->InstanceNumber));
    RegisterState(InstancePauses.back().get());
  }
}

// helper method to enforce correct initialising order of worldmanager
SDL_Window* Application::InitAndGetWindow(RenderSystem& Render) {
  Render.Configure(SceneSetup());
  Render.Init();
  return Render.GetSDLWindow();
}

InputListener& Application::UpdateAndReturn() {
  Input.Update();
  return Input;
}
// state reactive loop, until the game window is closed. every frame's work
// but the simulation's ticks has finished by the end of its iteration, and
// those are waited for once the window closes, so leaving leaves nothing
// running, and main shuts the rest down: closing the window ends the
// process, console and all
void Application::Loop() {
  RenderSystem& RenderSingleton = RenderSystem::GetInstance();
  InputAnalyser& InputAnalysisSingleton = InputAnalyser::GetInstance();
  auto LastFrameStart = std::chrono::steady_clock::now();
  auto PacedFrameStart = LastFrameStart;
  while (!RenderSingleton.IsWindowClosed() && !FuzzOver() &&
         !(Drive && Drive->Quitting())) {
    if (Fuzz) {
      Watchdog->Beat();
      FuzzFrame();
    }
    std::vector<std::future<void>> Futures;
    Futures.reserve(1);

    // ticks that have just finished are drawn this frame: their positions
    // are already on the render queue
    CollectTicks(false);
    if (Drive) {
      // after the ticks are collected, so with none running the commands may
      // read the world
      const auto Started = std::chrono::steady_clock::now();
      Drive->Frame(
          std::chrono::duration<double, std::milli>(Started - LastFrameStart)
              .count());
      LastFrameStart = Started;
    }
    // the last frame's length: this one is only measured once it is drawn
    float DT = RenderSingleton.GetDeltaTime();

    // input first, so what it asks for is drawn this frame. SDL wants its
    // events pumped on the thread that owns the window, and the overseer
    // reads and writes the listener's devices and queues below - it used to
    // run on a pool thread alongside ReviseAndUpdate, so the two could touch
    // them at once
    {
      ZoneScopedN("InputUpdate");
      PERF_ZONE("frame/Input");
      Input.Update();
      ShowLobbySeats();
    }
    {
      ZoneScopedN("InstancesUpdate");
      PERF_ZONE("frame/Instances");
      Instances.ReviseAndUpdate(DT);
    }

    // an instance registered by the update above has no pages yet, and both it
    // and the render system it builds them through are only safe to touch from
    // this thread
    {
      PERF_ZONE("frame/SyncInstanceStates");
      SyncInstanceStates();
    }

    // what the instances just asked of this thread, the camera included
    {
      PERF_ZONE("frame/AppQueue");
      AppQueue->Dispatch();
    }

    // the simulation moves in fixed ticks, as many as this frame's time
    // makes due - often none at a high frame rate. the clock is only touched
    // here, on the main thread, and the ticks run on a pool thread.
    // paused, no time passes for the world. a match can't be paused, the
    // other machines go on without this one's say
    const float Elapsed =
        Fuzz ? DT * kFuzzSpeed : (Drive ? DT * Drive->Speed() : DT);
    const int Due = (Paused && !Match) ? 0 : SimTicks.Advance(Elapsed);
    if (TicksRun.valid()) {
      // the last ticks are still running: the time is kept for once they
      // are done, rather than piling up more behind them
      SimTicks.Refund(Due);
    } else if (Due > 0) {
      TicksSubmitted = Due;
      TicksRun = Workers.submit_task([this, Due]() {
        ZoneScopedN("SimTicks");
        PERF_ZONE("sim/TickBatch");
        return RunTicks(
            Due, kSimTickSeconds,
            [this]() {
              ZoneScopedN("SimTick");
              PERF_ZONE("sim/Tick");
              bool Ran = true;
              if (!Match) {
                if (FuzzSim && ++FuzzTicks % 4 == 0) {
                  FuzzSim->Give(&WM, kOfflineFirstPlayerId);
                }
                if (FuzzSim && FuzzTicks % 200 == 0) {
                  const auto Things =
                      WM.GetRegistry().view<TransformComponent>().size();
                  fmt::print(stderr, "FUZZ: tick {}, {} things in the world\n",
                             FuzzTicks.load(), Things);
                }
                const auto TickStart = std::chrono::steady_clock::now();
                WM.Step();
                if (Drive) {
                  Drive->NoteTick(std::chrono::duration<double, std::milli>(
                                      std::chrono::steady_clock::now() -
                                      TickStart)
                                      .count());
                }
              } else {
                // false while waiting on another machine: the frame goes on
                Ran = Match->TryStep(&WM);
              }
              if (Ran) Watch->OnTick(WM.GetRegistry());
              return Ran;
            });
      });
    } else if (!Match && !Paused && !WM.CompFactory->CommandQueue->Empty()) {
      // offline, a click needn't wait for the next tick to be seen
      TicksSubmitted = 0;
      TicksRun = Workers.submit_task([this]() {
        ZoneScopedN("SimCommandsNow");
        WM.ApplyCommandsNow();
        return 0;
      });
    } else if (WM.CompFactory->HasLocalWork()) {
      // a selection is this machine's alone, so in a match too it is shown
      // without waiting for a tick, or for lockstep's input delay
      TicksSubmitted = 0;
      TicksRun = Workers.submit_task([this]() {
        ZoneScopedN("SimLocalCommandsNow");
        WM.ApplyLocalCommands();
        return 0;
      });
    }

    // all drawing needs to be run on the main thread. the units are drawn
    // as far between the simulation's last two ticks as the clock has got
    // into the next one. while ticks are running they are held at the last
    // one, which is as far as the simulation has got
    {
      ZoneScopedN("RenderFrame");
      PERF_ZONE("frame/RenderFrame");
      RenderSingleton.RenderFrame(TicksRun.valid() && TicksSubmitted > 0
                                      ? 1.f
                                      : SimTicks.Alpha());
      if (const auto* Ui = RenderSingleton.GetOverlayController()) {
        Watch->OnFrame([Ui]() { return DumpUi(*Ui); });
      }
      const RenderTimings& Timings = RenderSingleton.GetTimings();
      TracyPlot("RenderQueueMs", Timings.QueueMs);
      TracyPlot("UiUpdateMs", Timings.UiUpdateMs);
      TracyPlot("UiRenderMs", Timings.UiRenderMs);
      TracyPlot("UiDraws", static_cast<int64_t>(Timings.UiDraws));
      TracyPlot("RenderFrameMs", Timings.TotalMs);
    }

    Futures.push_back(
        Workers.submit_task([&InputAnalysisSingleton, DT]() {
          ZoneScopedN("InputAnalysis");
          PERF_ZONE("frame/InputAnalysis");
          InputAnalysisSingleton.Update(DT);
        }));

    {
      ZoneScopedN("StateUI");
      PERF_ZONE("frame/StateUI");
      StateManager.MaintainActiveStateUI();
    }

    // time here is the main thread idle, held up by the pool
    ZoneScopedN("WaitForWorkers");
    PERF_ZONE("frame/WaitForWorkers");
    for (auto& Future : Futures) {
      Future.wait();
    }
    if (MaxFps > 0) {
      PERF_ZONE("frame/Pace");
      const auto Now = std::chrono::steady_clock::now();
      const auto Wait = FrameWait(Now - PacedFrameStart, MaxFps);
      if (Wait > std::chrono::nanoseconds::zero()) {
        std::this_thread::sleep_for(Wait);
      }
      PacedFrameStart = std::chrono::steady_clock::now();
    }
    FrameMark;
  }
  CollectTicks(true);
  for (const auto& [Name, Count] : FuzzPressed) {
    fmt::print(stderr, "FUZZ-UI: {} pressed {} times\n", Name, Count);
  }
}

void Application::CollectTicks(bool Wait) {
  if (!TicksRun.valid() ||
      (!Wait && TicksRun.wait_for(std::chrono::seconds(0)) !=
                    std::future_status::ready)) {
    return;
  }
  // ticks a match couldn't run yet, or a slow simulation didn't get to, are
  // run by later frames, unless the match is over
  const int Owed = TicksSubmitted - TicksRun.get();
  if (!Match || !Match->Ended()) {
    SimTicks.Refund(Owed);
  }
}
