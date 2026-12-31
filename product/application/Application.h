// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <BS_thread_pool.hpp>
#include <atomic>  // NOLINT(build/include_order)
#include <chrono>  // NOLINT(build/include_order)
#include <future>  // NOLINT(build/include_order)
#include <map>  // NOLINT(build/include_order)
#include <memory>  // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)
#include <optional>  // NOLINT(build/include_order)
#include <unordered_set>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "ApplicationStateManager.h"
#include "BaseState.h"
#include "BrowserState.h"
#include "engine/core/ConfigEvent.h"
#include "engine/core/FrameWatchdog.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "GamePlayState.h"
#include "DriveRunner.h"
#include "engine/input/FuzzInput.h"
#include "engine/input/FuzzPads.h"
#include "input/InputAnalyser.h"
#include "engine/input/InputListener.h"
#include "input/InputTranslator.h"
#include "InstanceMenuState.h"
#include "InstanceOptionState.h"
#include "LoadingState.h"
#include "LobbyState.h"
#include "MainOptionState.h"
#include "MenuState.h"
#include "engine/net/LanBrowser.h"
#include "engine/net/LobbySeats.h"
#include "net/NetMatch.h"
#include "net/NetOptions.h"
#include "engine/net/NetSession.h"
#include "PausedState.h"
#include "engine/render/RenderSystem.h"
#include "sim/FuzzOrders.h"
#include "engine/sim/SimClock.h"
#include "sim/StateDump.h"
#include "StateEvent.h"
#include "sim/WorldManager.h"
#include "instance/instanceOverseer.h"
#include "net/GlobeTerms.h"
#include "render/WorldScene.h"
#include "sim/SimTick.h"
class Application {
  friend class DriveRunner;

 public:
  // Net is how the command line asked this machine to play: offline, which
  // leaves the choice to the menu, or straight into hosting or joining
  explicit Application(const NetOptions& Net = NetOptions());
  void Start();

 private:
  // the main thread's one inbox. the states' UI callbacks, the options pages
  // and the instances' camera requests all arrive here, and Loop dispatches
  // it once a frame, first. anything already on the main thread calls the
  // class it wants directly. declared before everything handed it, so it is
  // built first
  std::unique_ptr<EventBus> Appbus;
  std::unique_ptr<EventQueue> AppQueue;
  bool Init();

  void Loop();
  SDL_Window* InitAndGetWindow(RenderSystem& Render);
  InputListener& UpdateAndReturn();
  // the one worker pool: the simulation's ticks, every instance's frame and
  // the input analysis run on it. all but the ticks are waited on before a
  // frame ends (see TicksRun)
  BS::thread_pool<> Workers;
  ApplicationStateManager StateManager;
  RenderSystem& RenderSingleton;
  // what it draws. made before Input, which starts the renderer
  WorldScene* World;

  InputListener Input;
  WorldManager WM;
  // how many of the simulation's fixed ticks each frame runs
  SimClock SimTicks{kSimTickSeconds};
  // the ticks running on the pool, and how many were asked of them. they may
  // outlast the frame that started them: frames go on drawing while a long
  // tick runs, and no more are started until it is done
  std::future<int> TicksRun;
  int TicksSubmitted = 0;
  // takes the running ticks' result once they're done, giving the clock back
  // any they didn't run. Wait blocks until they are: anything that changes
  // what a tick reads from here (the match, the session) waits first
  void CollectTicks(bool Wait);
  InstanceOverseer Instances;
  // the connection to the other machines, from the lobby on, or null
  // offline. before the match, which holds its queues
  std::unique_ptr<NetSession> Session;
  // the match the simulation steps in, or null offline (NetMatch.h)
  std::unique_ptr<NetMatch> Match;
  // writes the game state while a watcher is open. world thread only
  std::unique_ptr<StateWatch> Watch;
  NetOptions StartupNet;

  // the stability sweep (--fuzz): plays at random, as the same seed always
  // plays, and closes when its time is up. none without the option
  std::unique_ptr<FuzzInput> Fuzz;
  std::unique_ptr<FuzzOrders> FuzzSim;
  FuzzPads FuzzPadSet;
  int FuzzPadsHeld = 0;
  std::unique_ptr<FrameWatchdog> Watchdog;
  // frames a second the loop is held to, 0 for as many as it can draw
  int MaxFps = 0;
  // played from outside (--drive), or null
  std::unique_ptr<DriveRunner> Drive;
  std::chrono::steady_clock::time_point FuzzEnd;
  AppState FuzzState = AppState::MENU;
  int FuzzStateFrames = 0;
  int FuzzGameFrames = 0;
  // ticks run, on the world thread, which gives the orders
  std::atomic<int> FuzzTicks{0};
  // a frame of the sweep: moves the game through its screens, and plays it
  void FuzzFrame();
  bool FuzzOver() const;
  void FuzzPressUi(int Width, int Height);
  void FuzzWindow();
  // what the sweep has pressed, by element name, listed when it ends
  std::map<std::string, int> FuzzPressed;
  int FuzzMinimisedFor = 0;
  // whether this machine is the lobby's host, for what the lobby shows
  bool Hosting = false;
  // online, in the lobby: how many machines are in, every machine's seats as
  // the host last said, and what this machine last told the others of its
  // seats and (hosting) its globe settings
  int MachinesIn = 1;
  std::vector<LobbySeat> OnlineSeats;
  std::vector<LobbySeat> SentSeats;
  std::optional<GlobeTerms> SentTerms;
  // the games on this network, looked for only while the join page is open,
  // and as it last listed them
  std::unique_ptr<LanBrowser> Lan;
  std::vector<LanGame> LanGames;
  // tells the other machines what changed since the last frame
  void SendLobbyChanges();
  MenuState Menu;
  LoadingState Loading;
  GameState Game;
  PauseState Pause;
  MainOptionState Options;
  LobbyState Lobby;
  BrowserState Browse;

  // every state built at startup, as the base type - the only list Init needs
  std::vector<BaseState*> AllStates();

  // start driving a state: it is scaled with the rest, follows every later
  // transition, builds its UI, and is brought up to whichever state the app is
  // already in, so a state added mid run is no different to one added at boot
  void RegisterState(BaseState* State);

  // hand a config reload to the render system and to every instance, each on
  // the thread it is safe to touch it from
  void BroadcastConfigChange(ConfigAppliedEvent Event);

  // a controller instance only exists once its pad has been plugged in, so its
  // pages are built the first frame after that rather than up front
  void SyncInstanceStates();

  // the lobby, on the main thread. the session's lobby events arrive in the
  // app's inbox (NetSession.h)
  void OpenLobby(const NetOptions& Net);
  void OnOpenLobby(const OpenLobbyEvent& Event);
  // the lobby's start button
  void OnStartGame();
  // the lobby's seat list, from the roster, while the lobby is open
  void ShowLobbySeats();
  void OnLobbyStatus(const LobbyStatusEvent& Event);
  void OnSeatsWanted();
  void OnMatchStarted(const MatchStartedEvent& Event);
  void OnLobbyEnded(const LobbyEndedEvent& Event);
  // starts or stops looking for games as the join page opens or closes
  void FollowBrowser();
  void OnJoinLanGame(const JoinLanGameEvent& Event);

  // the game is starting: seats are settled and player ids given out
  // (PlayerNumbering.h), offline here, online when the match starts
  void OnChangeState(const ChangeStateEvent& Event);

  // an instance's pause button, sent up from its thread
  void OnPauseRequest(const PauseActionCommand& Cmd);
  // the whole application is on the pause menu. offline, the world stops
  bool Paused = false;

  // tells Instance whether its player is in the game, which only the GAME
  // state is: anywhere else the world is out of reach (GameplayActiveEvent)
  void SendGameplayActive(GameInstance* Instance);

  std::vector<std::unique_ptr<InstanceMenuState>> InstanceMenus;
  std::vector<std::unique_ptr<InstanceOptionState>> InstanceOptions;
  std::vector<std::unique_ptr<PauseState>> InstancePauses;

  // instances already dealt with, so an instance is never handed a second set
  // of pages, and one deliberately skipped is not reconsidered every frame
  std::unordered_set<int> InstancesWithPages;
};
