// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "engine/core/SimMath.h"
#include "sim/CityBuildings.h"
#include "sim/Roads.h"

class Globe;

// a city's ground: a disc round where it stands, as wide as the people it
// houses need, with a house drawn for every PeoplePerHouse of them. what is
// still to come is in docs/CityEconomy.md

// as a city's blueprint gives it. Radius is the zone's at the city's
// starting capacity; HouseMesh is a file in resources/globe/mesh
struct ZoneSpec {
  float Radius = 0.f;
  int32_t PeoplePerHouse = 0;
  std::string HouseMesh;
};

struct CityZoneComponent {
  ZoneSpec Spec;
  // the capacity Spec.Radius is for, and the radius now
  int32_t BaseCapacity = 0;
  float Radius = 0.f;
  // where the zone is centred: the city's own ground, or back from the sea
  Vec3 Middle;
};

// a zone's radius once it houses Capacity: as much ground a head as it
// started with. Spec's own with no base, or no limit, to go by
float ZoneRadius(const ZoneSpec& Spec, int32_t BaseCapacity,
                 int32_t Capacity);

// a point on the ground, with Up the surface normal there
struct GroundPoint {
  Vec3 Position;
  Vec3 Up;
  bool operator==(const GroundPoint&) const = default;
};

// where a city's zone line and houses stand: a closed loop round the zone,
// and Houses spread evenly across it, nearest the middle first. each on
// Ground's drawn surface and tilted with it when there is one, otherwise on
// the plane through Centre
struct CityLayout {
  std::vector<GroundPoint> Outline;
  std::vector<GroundPoint> Houses;
};
CityLayout LayOutCity(const Vec3& Centre, const Vec3& Up, float Radius,
                      int32_t Houses, const Globe* Ground);

// a zone of Radius round Centre as it stands on Ground: pushed back from the
// sea, so that none of it is in the water, and shrunk only where there is no
// room on the land. Coast is whether the zone touches the sea. Up is the
// surface normal at Centre
struct ZoneFit {
  Vec3 Middle;
  float Radius = 0.f;
  bool Coast = false;
};
ZoneFit FitZone(const Vec3& Centre, const Vec3& Up, float Radius,
                const Globe& Ground);

// the straight way from From to To as the ground under it: Steps stretches,
// each point on Ground's drawn surface (or on the line itself with no
// Ground). a road that follows the ground rather than cutting through it
std::vector<GroundPoint> GroundLine(const Vec3& From, const Vec3& To,
                                    int Steps, const Globe* Ground);

// the houses a city of Capacity people has: none with no PeoplePerHouse
int32_t HousesFor(const ZoneSpec& Spec, int32_t Capacity);

// something a city can build, as its blueprint lists it: Name is what a
// StartCityProjectCommand asks for, Label what its button says. it costs
// its owner Cost to start (Treasury.h), and takes Points of construction
// from the city's construction buildings, whose inputs are its materials
// (CityBuildings.h). then it houses Capacity more people, adds Levels to its
// buildings by name (up to their caps) and Storage to what it can store of
// each good
struct CityProjectSpec {
  std::string Name;
  std::string Label;
  int32_t Points = 0;
  int32_t Capacity = 0;
  int64_t Cost = 0;
  std::vector<std::pair<std::string, int32_t>> Levels;
  int32_t Storage = 0;
  bool operator==(const CityProjectSpec&) const = default;
};

// a city's projects: what it can build, and the one under way, if any. a
// city builds one thing at a time, projects and funded levels (CityBuildings.h)
// alike, in the order they joined its line
struct CityProjectsComponent {
  std::vector<CityProjectSpec> Available;
  // an index into Available, or -1 for none
  int32_t Active = -1;
  // the construction done towards it, and needed, kWorkPerUnit a point
  int64_t Done = 0;
  int64_t Needed = 0;
  // indexes into Available of the projects waiting their turn, paid for,
  // first in line first, and the ticket each took (CityBuildingsComponent::
  // NextTicket; one missing is the oldest). each starts when the project or
  // level before it, by ticket, is built
  std::vector<int32_t> Queued;
  std::vector<int64_t> QueuedAt;

  // starts the project called Name. false, changing nothing, while another
  // is under way or for a project the city can't build
  bool Start(const std::string& Name);
  // puts the project called Name last in line, as Ticket. false, changing
  // nothing, for a project the city can't build, or one already under way or
  // waiting
  bool Enqueue(const std::string& Name, int64_t Ticket = 0);
  // how far the project under way is, 0 to 100. 0 with none
  int32_t Percent() const;
};

// one tick on every city's project: the construction its buildings did
// since the last goes to it, or with none under way to its first queued
// level (BuildQueuedLevel), and is lost with neither. what has waited longest,
// a queued project or the first queued level, goes next. a project that
// finishes adds its capacity to the city's people (CityPopulationComponent),
// and its levels to its buildings (AddLevels). a road its city has been asked
// for (CityRoadsComponent) is built in the same line, as it joined it, and
// each stretch laid is added to Laid, if given. returns the cities whose
// project finished, in entity order
std::vector<entt::entity> AdvanceCityProjects(
    entt::registry* Registry, std::vector<RoadLaid>* Laid = nullptr);

// a thing a city is building or has waiting (ConstructionLine): a project or
// a road, which its state pays for, or a level, paid for by its Funders.
// Percent is how far the one being built is, 0 to 100, and 0 for those
// waiting. a level
// the state has opened to investors, who have yet to fund it, is Open
struct ConstructionItem {
  std::string Label;
  std::vector<Stake> Funders;
  int32_t Percent = 0;
  bool Project = false;
  bool Open = false;
  bool operator==(const ConstructionItem&) const = default;
};

// what City is building, then what waits, each as it joined the city's line,
// and the levels opened to investors last. any component may be null
std::vector<ConstructionItem> ConstructionLine(
    const CityBuildingsComponent* Buildings,
    const CityProjectsComponent* Projects,
    const CityRoadsComponent* Roads = nullptr);
