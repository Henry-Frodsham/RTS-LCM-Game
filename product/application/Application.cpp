// Copyright (c) 2025 Henry Frodsham
#include "Application.h"

#include <memory>
#include <utility>
#include <vector>
Application::Application(NetSession* Session)
    : IndependantThreads(std::thread::hardware_concurrency()),
      RenderSingleton(RenderSystem::GetInstance()),
      Input(InputListener(InitAndGetWindow(RenderSingleton))),
      WM(RenderSingleton.LinksForSimulation()),
      Instances(&UpdateAndReturn(), WM.CompFactory, Appbus, AppQueue),
      StateManager(ApplicationStateManager()),
      Appbus(new EventBus()),
      AppQueue(new EventQueue(Appbus)),
      Menu(AppQueue),
      Loading(AppQueue),
      Game(AppQueue),
      Pause(AppQueue),
      Options(AppQueue),
      GlobeOptions(AppQueue) {
  // the globe is built after the simulation exists. the render side sends
  // it to the simulation's inbox once it is, rather than the world thread
  // reading it from the render side
  RenderSingleton.SendGlobeTo(WM.CompFactory->LinkInbox.get());

  if (Session != nullptr) {
    const MatchSettings& Terms = Session->Settings();
    Match = std::make_unique<NetMatch>(Terms, Session->Incoming(),
                                       Session->Outgoing());
    RenderSingleton.GetGlobeInterface()->FixSettings(
        Terms.Seed, Terms.Subdivisions, Terms.Radius);
  }
}

std::vector<BaseState*> Application::AllStates() {
  return {&Menu, &Loading, &Game, &Pause, &Options, &GlobeOptions};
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

  for (BaseState* State : AllStates()) {
    RegisterState(State);
  }

  return false;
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
// spread across the render thread and every instance thread. neither is safe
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
  for (GameInstance* Instance : Instances.GetInstances()) {
    if (InstancesWithPages.count(Instance->InstanceNumber) > 0) {
      continue;
    }
    InstancesWithPages.insert(Instance->InstanceNumber);

    if (Instance->InstanceNumber == PrimaryStateOwner() ||
        Instance->InstanceDevice == nullptr ||
        Instance->InstanceDevice->InputType != InputDeviceType::CONTROLLER) {
      continue;
    }

    InstanceMenus.push_back(std::make_unique<InstanceMenuState>(
        AppQueue, Instance->InstanceDevice, Instance->InstanceNumber));
    RegisterState(InstanceMenus.back().get());

    InstanceOptions.push_back(std::make_unique<InstanceOptionState>(
        AppQueue, Instance->InstanceDevice, Instance->InstanceNumber));
    RegisterState(InstanceOptions.back().get());
  }
}

// helper method to enforce correct initialising order of worldmanager
SDL_Window* Application::InitAndGetWindow(RenderSystem& Render) {
  Render.Init();
  return Render.GetSDLWindow();
}

InputListener& Application::UpdateAndReturn() {
  Input.Update();
  return Input;
}
// state reactive loop, until the game window is closed. every frame's work
// has finished by the end of its iteration, so leaving between two leaves
// nothing running, and main shuts the rest down: closing the window ends the
// process, console and all
void Application::Loop() {
  RenderSystem& RenderSingleton = RenderSystem::GetInstance();
  InputAnalyser& InputAnalysisSingleton = InputAnalyser::GetInstance();
  while (!RenderSingleton.IsWindowClosed()) {
    AppQueue->Dispatch();
    std::vector<std::future<void>> Futures;
    Futures.reserve(3);

    // all drawing needs to be run on the main thread. the
    // units are drawn as far between the simulation's last two ticks as the
    // clock has got into the next one. both were last moved on in the
    // previous frame, and its ticks have all finished by now
    RenderSingleton.RenderFrame(SimTicks.Alpha());
    float DT = RenderSingleton.GetDeltaTime();
    // the simulation moves in fixed ticks, as many as this frame's time
    // makes due - often none at a high frame rate. the clock is only touched
    // here, on the main thread, and the ticks run on a pool thread as before
    const int Ticks = SimTicks.Advance(DT);
    if (Ticks > 0) {
      Futures.push_back(IndependantThreads.submit_task([this, Ticks]() {
        for (int i = 0; i < Ticks; ++i) {
          if (!Match) {
            WM.Step();
          } else if (!Match->TryStep(&WM)) {
            break;  // waiting on another machine: the frame goes on
          }
        }
      }));
    }

    // on this thread, before the instances run. SDL wants its events pumped
    // on the thread that owns the window, and the overseer reads and writes
    // the listener's devices and queues below - it used to run on a pool
    // thread alongside ReviseAndUpdate, so the two could touch them at once.
    // input polled here also reaches the instances this frame rather than
    // the next
    Input.Update();

    Instances.ReviseAndUpdate(DT);

    // an instance registered by the update above has no pages yet, and both it
    // and the render system it builds them through are only safe to touch from
    // this thread
    SyncInstanceStates();

    Futures.push_back(
        IndependantThreads.submit_task([&InputAnalysisSingleton, DT]() {
          InputAnalysisSingleton.Update(DT);
        }));

    StateManager.MaintainActiveStateUI();

    for (auto& Future : Futures) {
      Future.wait();
    }
  }
}
