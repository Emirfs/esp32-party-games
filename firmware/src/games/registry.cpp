#include "registry.h"

#include <cstring>

#include "likely.h"
#include "same.h"
#include "spy.h"
#include "vampires.h"
#include "wrote.h"

namespace games {

namespace {
const GameInfo* const kGames[] = {&Vampires::kInfo, &Spy::kInfo, &Likely::kInfo, &Spy::kImpostorInfo,
                                    &WhoWrote::kInfo, &SameMind::kInfo};
constexpr size_t kCount = sizeof kGames / sizeof kGames[0];
}  // namespace

size_t count() { return kCount; }

const GameInfo& info(size_t index) { return *kGames[index < kCount ? index : 0]; }

const GameInfo* find(const char* id) {
  if (id == nullptr) return nullptr;
  for (const GameInfo* g : kGames)
    if (strcmp(g->id, id) == 0) return g;
  return nullptr;
}

std::unique_ptr<Game> create(const char* id, GameHost& host) {
  const GameInfo* g = find(id);
  if (g == &Vampires::kInfo) return std::unique_ptr<Game>(new Vampires(host));
  if (g == &Spy::kInfo) return std::unique_ptr<Game>(new Spy(host));
  if (g == &Likely::kInfo) return std::unique_ptr<Game>(new Likely(host));
  if (g == &Spy::kImpostorInfo) return std::unique_ptr<Game>(new Spy(host, Spy::Variant::Impostor));
  if (g == &WhoWrote::kInfo) return std::unique_ptr<Game>(new WhoWrote(host));
  if (g == &SameMind::kInfo) return std::unique_ptr<Game>(new SameMind(host));
  return nullptr;
}

}  // namespace games
