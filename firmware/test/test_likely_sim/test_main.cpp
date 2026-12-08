// Bot simulator: seeded random Who's Most Likely games with valid and invalid
// votes, random timers, admin skips, disconnects and snapshot/restore into a
// fresh instance. Rejected moves must change nothing, scores must follow the
// rules, and anonymous votes must never show up in another phone's view.

#include <unity.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "../test_vampires/fake_host.h"
#include "games/likely.h"

using Phase = Likely::Phase;

void setUp() {}
void tearDown() {}

namespace {

constexpr int kGames = 2000;
constexpr int kMaxSteps = 5000;

void parseOrFail(json::Doc& doc, const std::string& text) {
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
}

// Anonymous votes: before the end nobody sees another player's vote or score.
void checkViews(const Likely& g, bool openVotes) {
  const bool end = g.phase() == Phase::End;
  for (int viewer = -1; viewer < kMaxPlayers; ++viewer) {
    json::Doc doc;
    parseOrFail(doc, viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer));
    const json::Value v = doc.root();
    const bool seated = viewer >= 0 && hasPid(g.seated(), viewer);
    const json::Value players = v["players"];
    TEST_ASSERT_EQUAL(countPids(g.seated()), static_cast<int>(players.size()));
    for (size_t i = 0; i < players.size(); ++i) {
      const int p = players[i]["pid"].integer(-1);
      const bool shown = !players[i]["score"].isNull();
      TEST_ASSERT_EQUAL(end || openVotes || (seated && p == viewer), shown);
      if (shown) TEST_ASSERT_EQUAL(g.scoreOf(p), players[i]["score"].integer(-1));
    }
    if (g.phase() == Phase::Reveal) {
      TEST_ASSERT_EQUAL(openVotes, !v["reveal"]["votes"].isNull());
      TEST_ASSERT_EQUAL(openVotes, !v["reveal"]["scored"].isNull());
    }
  }
}

struct Stats {
  long steps = 0;
  int restores = 0;
  int points = 0;
};

void playOne(uint64_t seed, Stats& stats) {
  Rng r(seed * 104729 + 3);
  auto host = std::unique_ptr<FakeHost>(new FakeHost(seed));
  auto g = std::unique_ptr<Likely>(new Likely(*host));

  const int n = 3 + static_cast<int>(r.below(13));
  int seats[kMaxPlayers];
  for (int i = 0; i < kMaxPlayers; ++i) seats[i] = i;
  r.shuffle(seats, kMaxPlayers);
  PlayerMask players = 0;
  for (int i = 0; i < n; ++i) players |= static_cast<PlayerMask>(1u << seats[i]);

  const bool openVotes = r.below(2) == 0;
  const int rounds = 3 + static_cast<int>(r.below(8));
  char options[96];
  snprintf(options, sizeof options, "{\"openVotes\":%s,\"rounds\":%d,\"voteSec\":%d}", openVotes ? "true" : "false",
           rounds, static_cast<int>(r.below(150)));
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options, strlen(options)));
  TEST_ASSERT_NULL(g->setup(players, doc.root()));

  int expected[kMaxPlayers] = {};
  int step = 0;
  for (; step < kMaxSteps && !g->finished(); ++step) {
    const std::string before = g->save();
    const Phase phase = g->phase();
    int votes[kMaxPlayers];
    for (int p = 0; p < kMaxPlayers; ++p) votes[p] = g->voteOf(p);
    const char* err = nullptr;
    switch (r.below(8)) {
      case 0: host->fire(*g); break;
      case 1: err = g->adminSkip(); break;
      case 2: host->offline ^= static_cast<PlayerMask>(1u << r.below(kMaxPlayers)); break;
      case 3: {
        auto host2 = std::unique_ptr<FakeHost>(new FakeHost(seed + 99991));
        host2->offline = host->offline;
        auto g2 = std::unique_ptr<Likely>(new Likely(*host2));
        TEST_ASSERT_TRUE(g2->load(reinterpret_cast<const uint8_t*>(before.data()), before.size()));
        TEST_ASSERT_EQUAL_STRING(boardViewOf(*g).c_str(), boardViewOf(*g2).c_str());
        host = std::move(host2);
        g = std::move(g2);
        ++stats.restores;
        break;
      }
      default: {
        const int pid = static_cast<int>(r.below(kMaxPlayers));
        const char* kinds[] = {"vote", "vote", "vote", "ack"};
        long long phaseId = g->phaseId();
        if (r.below(10) == 0) phaseId -= 1;
        const int target = static_cast<int>(r.below(kMaxPlayers + 1)) - 1;
        err = sendMsg(*g, pid, kinds[r.below(4)], phaseId, target);
        break;
      }
    }
    if (err) TEST_ASSERT_TRUE_MESSAGE(before == g->save(), err);

    // Independent scoring model: on Ask -> Reveal, everyone who picked a
    // most-voted player scores one point.
    if (phase == Phase::Ask && g->phase() == Phase::Reveal) {
      for (int p = 0; p < kMaxPlayers; ++p) votes[p] = g->voteOf(p);
      int count[kMaxPlayers] = {};
      int best = 0;
      for (int p = 0; p < kMaxPlayers; ++p)
        if (hasPid(players, p) && votes[p] >= 0 && ++count[votes[p]] > best) best = count[votes[p]];
      for (int p = 0; p < kMaxPlayers; ++p)
        if (hasPid(players, p) && votes[p] >= 0 && count[votes[p]] == best) ++expected[p], ++stats.points;
    }
    for (int p = 0; p < kMaxPlayers; ++p) TEST_ASSERT_EQUAL(expected[p], g->scoreOf(p));
    int asked = 0;
    for (uint32_t m = g->usedPrompts(); m; m &= m - 1) ++asked;
    TEST_ASSERT_EQUAL(g->round(), asked);
    if (step % 5 == 0) checkViews(*g, openVotes);
  }
  TEST_ASSERT_TRUE_MESSAGE(g->finished(), "game did not end");
  TEST_ASSERT_EQUAL(rounds, g->round());
  checkViews(*g, openVotes);
  stats.steps += step;

  int best = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (expected[p] > best) best = expected[p];
  for (int p = 0; p < kMaxPlayers; ++p)
    TEST_ASSERT_EQUAL(hasPid(players, p) && best > 0 && expected[p] == best, g->won(p));
}

}  // namespace

void test_random_games() {
  Stats stats;
  for (uint64_t seed = 1; seed <= kGames; ++seed) playOne(seed, stats);
  char line[128];
  snprintf(line, sizeof line, "%d games, %ld steps, %d restores, %d points scored", kGames, stats.steps,
           stats.restores, stats.points);
  TEST_MESSAGE(line);
  TEST_ASSERT_TRUE(stats.points > 0);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_random_games);
  return UNITY_END();
}
