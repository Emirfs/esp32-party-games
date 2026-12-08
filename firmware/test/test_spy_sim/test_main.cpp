// Bot simulator: thousands of seeded random Who's the Spy and Impostor Word
// games (every other seed) with valid and
// invalid moves, random timers, admin skips, disconnects and snapshot/restore
// into a fresh instance. Rejected moves must change nothing, every view must
// parse and leak nothing, and every game must end by the rules.

#include <unity.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "../test_vampires/fake_host.h"
#include "games/spy.h"

using Phase = Spy::Phase;
using Winner = Spy::Winner;

void setUp() {}
void tearDown() {}

namespace {

constexpr int kGames = 3000;
constexpr int kMaxSteps = 5000;

struct Options {
  bool spyKnowsCategory = true;
  bool lastGuess = true;
  int rounds = 3;
};

// Random start options, some invalid; `eff` gets the values the game must use.
std::string randomOptions(Rng& r, Options& eff) {
  std::string s = "{";
  auto sep = [&] {
    if (s.size() > 1) s += ',';
  };
  auto boolOpt = [&](const char* name, bool& out) {
    switch (r.below(4)) {
      case 0: break;  // absent → default
      case 1: sep(), s += "\"" + std::string(name) + "\":true", out = true; break;
      case 2: sep(), s += "\"" + std::string(name) + "\":false", out = false; break;
      default: sep(), s += "\"" + std::string(name) + "\":\"yes\""; break;  // wrong type → default
    }
  };
  boolOpt("spyKnowsCategory", eff.spyKnowsCategory);
  boolOpt("lastGuess", eff.lastGuess);
  const int rounds = static_cast<int>(r.below(8)) - 1;  // -1..6
  if (r.below(4) != 0) {
    sep();
    s += "\"rounds\":" + std::to_string(rounds);
    if (rounds >= 1 && rounds <= 5) eff.rounds = rounds;
  }
  // Short clue/vote times are fine: the simulator fires timers by hand.
  if (r.below(2)) sep(), s += "\"clueSec\":" + std::to_string(static_cast<int>(r.below(700)));
  if (r.below(2)) sep(), s += "\"voteSec\":" + std::to_string(static_cast<int>(r.below(200)));
  s += "}";
  return s;
}

void parseOrFail(json::Doc& doc, const std::string& text) {
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
}

const char* shownRole(const json::Value& view, int pid) {
  const json::Value players = view["players"];
  for (size_t i = 0; i < players.size(); ++i) {
    const json::Value p = players[i];
    if (p["pid"].integer(-1) == pid) return p["role"].isString() ? p["role"].str() : nullptr;
  }
  return nullptr;
}

// Every view parses; before the end nobody sees more than the rules allow.
void checkViews(const Spy& g) {
  const bool end = g.phase() == Phase::End;
  for (int viewer = -1; viewer < kMaxPlayers; ++viewer) {
    json::Doc doc;
    parseOrFail(doc, viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer));
    const json::Value v = doc.root();
    const bool seated = viewer >= 0 && hasPid(g.seated(), viewer);
    for (int p = 0; p < kMaxPlayers; ++p) {
      if (!hasPid(g.seated(), p)) continue;
      const char* role = shownRole(v, p);
      const bool impostor = g.variant() == Spy::Variant::Impostor;
      const bool allowed = end || !hasPid(g.aliveMask(), p) || (seated && viewer == p && !impostor);
      TEST_ASSERT_EQUAL(allowed, role != nullptr);
      if (role) TEST_ASSERT_EQUAL_STRING(p == g.spy() ? (impostor ? "impostor" : "spy") : "civilian", role);
    }
    const json::Value secret = v["secret"];
    if (g.variant() == Spy::Variant::Impostor) {
      if (!end && !seated) {
        TEST_ASSERT_TRUE(secret.isNull());
      } else {
        TEST_ASSERT_EQUAL(g.category(), secret["pair"].integer(-1));
        const int side = !end && viewer == g.spy() ? 1 - g.word() : g.word();
        TEST_ASSERT_EQUAL(side, secret["side"].integer(-1));
        TEST_ASSERT_TRUE(secret["word"].isNull());
      }
    } else if (end) {
      TEST_ASSERT_EQUAL(g.word(), secret["word"].integer(-1));
    } else if (!seated) {
      TEST_ASSERT_TRUE(secret.isNull());
    } else if (viewer == g.spy()) {
      TEST_ASSERT_TRUE(secret["word"].isNull());
    } else {
      TEST_ASSERT_EQUAL(g.word(), secret["word"].integer(-1));
      TEST_ASSERT_EQUAL(g.category(), secret["category"].integer(-1));
    }
  }
}

struct Stats {
  long steps = 0;
  int maxSteps = 0;
  int spyWins = 0;
  int rightGuesses = 0;
  int restores = 0;
};

void playOne(uint64_t seed, Stats& stats) {
  Rng r(seed * 7919 + 1);
  auto host = std::unique_ptr<FakeHost>(new FakeHost(seed));
  const Spy::Variant variant = seed % 2 ? Spy::Variant::Spy : Spy::Variant::Impostor;
  auto g = std::unique_ptr<Spy>(new Spy(*host, variant));

  // Random seats, 4–15 players.
  const int n = 4 + static_cast<int>(r.below(12));
  int seats[kMaxPlayers];
  for (int i = 0; i < kMaxPlayers; ++i) seats[i] = i;
  r.shuffle(seats, kMaxPlayers);
  PlayerMask players = 0;
  for (int i = 0; i < n; ++i) players |= static_cast<PlayerMask>(1u << seats[i]);

  Options eff;
  const std::string options = randomOptions(r, eff);
  if (variant == Spy::Variant::Impostor) eff.lastGuess = false;  // the impostor never guesses
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options.c_str(), options.size()));
  TEST_ASSERT_NULL_MESSAGE(g->setup(players, doc.root()), options.c_str());
  const int spy = g->spy();
  TEST_ASSERT_TRUE(hasPid(players, spy));
  TEST_ASSERT_EQUAL(eff.rounds, g->rounds());

  int lastAlive = n;
  int step = 0;
  for (; step < kMaxSteps && !g->finished(); ++step) {
    const std::string before = g->save();
    const char* err = nullptr;
    switch (r.below(10)) {
      case 0:  // timer
        host->fire(*g);
        break;
      case 1:  // admin skip
        err = g->adminSkip();
        if (err) TEST_ASSERT_TRUE(g->phase() == Phase::Guess);
        break;
      case 2:  // a phone drops or comes back
        host->offline ^= static_cast<PlayerMask>(1u << r.below(kMaxPlayers));
        break;
      case 3: {  // power cut: resume from the snapshot in a fresh instance
        auto host2 = std::unique_ptr<FakeHost>(new FakeHost(seed + 1000003));
        host2->offline = host->offline;
        auto g2 = std::unique_ptr<Spy>(new Spy(*host2, variant));
        TEST_ASSERT_TRUE(g2->load(reinterpret_cast<const uint8_t*>(before.data()), before.size()));
        for (int p = -1; p < kMaxPlayers; ++p)
          TEST_ASSERT_EQUAL_STRING(privateViewOf(*g, p).c_str(), privateViewOf(*g2, p).c_str());
        host = std::move(host2);
        ++stats.restores;
        g = std::move(g2);
        break;
      }
      default: {  // a phone sends something, sometimes stale or illegal
        const int pid = static_cast<int>(r.below(kMaxPlayers));
        const char* kinds[] = {"ack", "vote", "act"};
        const char* kind = kinds[r.below(3)];
        long long phaseId = g->phaseId();
        if (r.below(8) == 0) phaseId -= 1;
        int target;
        if (strcmp(kind, "act") == 0 && g->phase() == Phase::Guess && r.below(2))
          target = g->choice(static_cast<int>(r.below(Spy::kGuessChoices)));
        else if (strcmp(kind, "vote") == 0 && r.below(2))
          target = spy;  // the table often suspects the right player, so the guess phase gets played
        else
          target = static_cast<int>(r.below(kMaxPlayers + 2)) - 2;  // -2..14
        err = sendMsg(*g, pid, kind, phaseId, target, strcmp(kind, "ack") != 0);
        break;
      }
    }
    if (err) TEST_ASSERT_TRUE_MESSAGE(before == g->save(), err);  // rejected: nothing changed

    const int alive = countPids(g->aliveMask());
    TEST_ASSERT_TRUE(alive == lastAlive || alive == lastAlive - 1);
    lastAlive = alive;
    TEST_ASSERT_TRUE((g->aliveMask() & ~players) == 0);
    TEST_ASSERT_TRUE(g->round() >= 1 && g->round() <= eff.rounds);
    if (step % 7 == 0) checkViews(*g);
  }
  TEST_ASSERT_TRUE_MESSAGE(g->finished(), "game did not end");
  stats.steps += step;
  if (step > stats.maxSteps) stats.maxSteps = step;
  if (g->winner() == Winner::Spy) ++stats.spyWins;
  if (g->guess() >= 0 && g->guess() == g->word()) ++stats.rightGuesses;
  checkViews(*g);

  // The winner follows from the end state.
  const bool spyAlive = hasPid(g->aliveMask(), spy);
  if (spyAlive) {
    TEST_ASSERT_EQUAL(static_cast<int>(Winner::Spy), static_cast<int>(g->winner()));
    TEST_ASSERT_TRUE(g->round() == eff.rounds || countPids(g->aliveMask()) <= 2);
  } else {
    const bool guessedRight = eff.lastGuess && g->guess() == g->word();
    TEST_ASSERT_EQUAL(static_cast<int>(guessedRight ? Winner::Spy : Winner::Civilians), static_cast<int>(g->winner()));
    if (!eff.lastGuess) TEST_ASSERT_EQUAL(-1, g->guess());
  }
  for (int p = 0; p < kMaxPlayers; ++p) {
    if (!hasPid(players, p)) TEST_ASSERT_FALSE(g->won(p));
    else TEST_ASSERT_EQUAL((p == spy) == (g->winner() == Winner::Spy), g->won(p));
  }
}

}  // namespace

void test_random_games() {
  Stats stats;
  for (uint64_t seed = 1; seed <= kGames; ++seed) playOne(seed, stats);
  char line[160];
  snprintf(line, sizeof line, "%d games, %ld steps (max %d), %d restores, spy won %d (%d by guessing the word)", kGames,
           stats.steps, stats.maxSteps, stats.restores, stats.spyWins, stats.rightGuesses);
  TEST_MESSAGE(line);
  // Both sides must be able to win.
  TEST_ASSERT_TRUE(stats.spyWins > 0 && stats.spyWins < kGames);
  TEST_ASSERT_TRUE(stats.rightGuesses > 0);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_random_games);
  return UNITY_END();
}
