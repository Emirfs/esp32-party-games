// Bot simulator for the typed-answer games (Same Mind, Who Wrote It): seeded
// random games with valid, invalid and oddly spelled answers, guesses, admin
// questions, timers, skips, disconnects and snapshot/restore into a fresh
// instance. Rejected moves must change nothing, scores must follow an
// independent model, and nobody may see another player's answer early.

#include <unity.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "../test_vampires/fake_host.h"
#include "core/text.h"
#include "games/same.h"
#include "games/wrote.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr int kGames = 1500;
constexpr int kMaxSteps = 6000;

// Answers: shared words in several spellings (to exercise matching), a token
// unique to the writer (to catch leaks), and junk the box must refuse.
std::string randomText(Rng& r, int pid) {
  static const char* kWords[] = {"Elma", "elma!", "ELMA", "Köpek", "kopek", "  armut ", "Çay", "cay", "İstanbul", "istanbul"};
  static const char* kJunk[] = {"", "   ", "\\u0001", "\\t\\n"};
  switch (r.below(6)) {
    case 0: return kJunk[r.below(4)];
    case 1: return "tok" + std::to_string(pid) + "z";
    default: return kWords[r.below(10)];
  }
}

const char* sendJson(Game& g, int pid, const std::string& text, bool admin = false) {
  json::Doc doc;
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
  return admin ? g.onAdmin(doc.root()) : g.onAction(pid, doc.root());
}

// Nobody but the writer sees an answer before the reveal.
template <typename G>
void checkNoEarlyLeak(const G& g, bool writing) {
  if (!writing) return;
  for (int viewer = -1; viewer < kMaxPlayers; ++viewer) {
    const std::string v = viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer);
    json::Doc doc;
    TEST_ASSERT_TRUE(doc.parse(v.c_str(), v.size()));
    for (int p = 0; p < kMaxPlayers; ++p) {
      if (p == viewer) continue;
      const std::string tok = "tok" + std::to_string(p) + "z";
      TEST_ASSERT_TRUE_MESSAGE(v.find(tok) == std::string::npos, v.c_str());
    }
  }
}

struct Stats {
  long steps = 0;
  int points = 0;
  int restores = 0;
};

PlayerMask randomSeats(Rng& r, int lo, int hi) {
  const int n = lo + static_cast<int>(r.below(static_cast<uint32_t>(hi - lo + 1)));
  int seats[kMaxPlayers];
  for (int i = 0; i < kMaxPlayers; ++i) seats[i] = i;
  r.shuffle(seats, kMaxPlayers);
  PlayerMask m = 0;
  for (int i = 0; i < n; ++i) m |= static_cast<PlayerMask>(1u << seats[i]);
  return m;
}

// Same Mind: scores at each Write -> Reveal follow the folded-answer groups.
void playSame(uint64_t seed, Stats& stats) {
  Rng r(seed * 31337 + 5);
  auto host = std::unique_ptr<FakeHost>(new FakeHost(seed));
  auto g = std::unique_ptr<SameMind>(new SameMind(*host));
  const PlayerMask players = randomSeats(r, 3, 15);
  const std::string options = "{\"rounds\":" + std::to_string(3 + r.below(6)) + "}";
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options.c_str(), options.size()));
  TEST_ASSERT_NULL(g->setup(players, doc.root()));

  int expected[kMaxPlayers] = {};
  int step = 0;
  for (; step < kMaxSteps && !g->finished(); ++step) {
    const std::string before = g->save();
    const SameMind::Phase phase = g->phase();
    const char* err = nullptr;
    switch (r.below(10)) {
      case 0: host->fire(*g); break;
      case 1: err = g->adminSkip(); break;
      case 2: host->offline ^= static_cast<PlayerMask>(1u << r.below(kMaxPlayers)); break;
      case 3: {
        auto host2 = std::unique_ptr<FakeHost>(new FakeHost(seed + 7));
        host2->offline = host->offline;
        auto g2 = std::unique_ptr<SameMind>(new SameMind(*host2));
        TEST_ASSERT_TRUE(g2->load(reinterpret_cast<const uint8_t*>(before.data()), before.size()));
        TEST_ASSERT_EQUAL_STRING(boardViewOf(*g).c_str(), boardViewOf(*g2).c_str());
        host = std::move(host2);
        g = std::move(g2);
        ++stats.restores;
        break;
      }
      case 4:
        err = sendJson(*g, -1,
                       "{\"t\":\"question\",\"phaseId\":" + std::to_string(g->phaseId() - r.below(2)) +
                           ",\"text\":\"" + (r.below(3) ? "Name a fruit" : " ") + "\"}",
                       true);
        break;
      default: {
        const int pid = static_cast<int>(r.below(kMaxPlayers));
        const long long phaseId = g->phaseId() - (r.below(10) == 0 ? 1 : 0);
        err = sendJson(*g, pid,
                       "{\"t\":\"answer\",\"phaseId\":" + std::to_string(phaseId) + ",\"text\":\"" +
                           randomText(r, pid) + "\"}");
        break;
      }
    }
    if (err) TEST_ASSERT_TRUE_MESSAGE(before == g->save(), err);

    if (phase == SameMind::Phase::Write && g->phase() == SameMind::Phase::Reveal) {
      // Independent model: group by folded text, biggest group(s) of 2+ score.
      char keys[kMaxPlayers][128];
      int size[kMaxPlayers] = {};
      for (int p = 0; p < kMaxPlayers; ++p) {
        keys[p][0] = '\0';
        if (hasPid(players, p) && g->answerOf(p)[0]) text::fold(g->answerOf(p), keys[p], sizeof keys[p]);
      }
      int best = 0;
      for (int p = 0; p < kMaxPlayers; ++p) {
        if (!hasPid(players, p) || !g->answerOf(p)[0]) continue;
        for (int q = 0; q < kMaxPlayers; ++q)
          if (hasPid(players, q) && g->answerOf(q)[0] && strcmp(keys[p], keys[q]) == 0) ++size[p];
        if (size[p] > best) best = size[p];
      }
      for (int p = 0; p < kMaxPlayers; ++p)
        if (best >= 2 && size[p] == best) ++expected[p], ++stats.points;
    }
    for (int p = 0; p < kMaxPlayers; ++p) TEST_ASSERT_EQUAL(expected[p], g->scoreOf(p));
    if (step % 5 == 0) checkNoEarlyLeak(*g, g->phase() == SameMind::Phase::Write);
  }
  TEST_ASSERT_TRUE_MESSAGE(g->finished(), "Same Mind game did not end");
  stats.steps += step;
}

// Who Wrote It: each Guess -> Reveal adds one point per right guess.
void playWrote(uint64_t seed, Stats& stats) {
  Rng r(seed * 7121 + 9);
  auto host = std::unique_ptr<FakeHost>(new FakeHost(seed));
  auto g = std::unique_ptr<WhoWrote>(new WhoWrote(*host));
  const PlayerMask players = randomSeats(r, 4, 12);
  const std::string options = "{\"rounds\":" + std::to_string(3 + r.below(4)) + "}";
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options.c_str(), options.size()));
  TEST_ASSERT_NULL(g->setup(players, doc.root()));

  int expected[kMaxPlayers] = {};
  int step = 0;
  for (; step < kMaxSteps && !g->finished(); ++step) {
    const std::string before = g->save();
    const WhoWrote::Phase phase = g->phase();
    const char* err = nullptr;
    switch (r.below(10)) {
      case 0: host->fire(*g); break;
      case 1: err = g->adminSkip(); break;
      case 2: host->offline ^= static_cast<PlayerMask>(1u << r.below(kMaxPlayers)); break;
      case 3: {
        auto host2 = std::unique_ptr<FakeHost>(new FakeHost(seed + 7));
        host2->offline = host->offline;
        auto g2 = std::unique_ptr<WhoWrote>(new WhoWrote(*host2));
        TEST_ASSERT_TRUE(g2->load(reinterpret_cast<const uint8_t*>(before.data()), before.size()));
        TEST_ASSERT_EQUAL_STRING(boardViewOf(*g).c_str(), boardViewOf(*g2).c_str());
        host = std::move(host2);
        g = std::move(g2);
        ++stats.restores;
        break;
      }
      case 4:
        err = sendJson(*g, -1,
                       "{\"t\":\"question\",\"phaseId\":" + std::to_string(g->phaseId()) +
                           ",\"text\":\"Your dream job?\"}",
                       true);
        break;
      case 5:
      case 6: {
        const int pid = static_cast<int>(r.below(kMaxPlayers));
        err = sendJson(*g, pid,
                       "{\"t\":\"answer\",\"phaseId\":" + std::to_string(g->phaseId()) + ",\"text\":\"" +
                           randomText(r, pid) + "\"}");
        break;
      }
      default: {
        const int pid = static_cast<int>(r.below(kMaxPlayers));
        const int k = g->count() > 0 && r.below(4) ? static_cast<int>(r.below(g->count()))
                                                   : static_cast<int>(r.below(kMaxPlayers + 1)) - 1;
        // Half the time a right guess, so points happen.
        const int target = r.below(2) && k >= 0 && k < g->count() ? g->authorOf(k)
                                                                   : static_cast<int>(r.below(kMaxPlayers));
        err = sendJson(*g, pid,
                       "{\"t\":\"act\",\"phaseId\":" + std::to_string(g->phaseId()) + ",\"answer\":" +
                           std::to_string(k) + ",\"target\":" + std::to_string(target) + "}");
        break;
      }
    }
    if (err) TEST_ASSERT_TRUE_MESSAGE(before == g->save(), err);

    if ((phase == WhoWrote::Phase::Guess || phase == WhoWrote::Phase::Write) && g->phase() == WhoWrote::Phase::Reveal) {
      for (int p = 0; p < kMaxPlayers; ++p) {
        if (!hasPid(players, p)) continue;
        for (int k = 0; k < g->count(); ++k)
          if (g->guessOf(p, k) == g->authorOf(k)) ++expected[p], ++stats.points;
      }
    }
    for (int p = 0; p < kMaxPlayers; ++p) TEST_ASSERT_EQUAL(expected[p], g->scoreOf(p));
    if (g->phase() == WhoWrote::Phase::Guess)
      for (int k = 0; k < g->count(); ++k) TEST_ASSERT_TRUE(hasPid(players, g->authorOf(k)));
    if (step % 5 == 0) checkNoEarlyLeak(*g, g->phase() == WhoWrote::Phase::Write);
  }
  TEST_ASSERT_TRUE_MESSAGE(g->finished(), "Who Wrote It game did not end");
  stats.steps += step;
}

}  // namespace

void test_random_games() {
  Stats same, wrote;
  for (uint64_t seed = 1; seed <= kGames; ++seed) {
    playSame(seed, same);
    playWrote(seed, wrote);
  }
  char line[200];
  snprintf(line, sizeof line, "Same Mind: %d games, %ld steps, %d restores, %d points; Who Wrote It: %ld steps, %d restores, %d points",
           kGames, same.steps, same.restores, same.points, wrote.steps, wrote.restores, wrote.points);
  TEST_MESSAGE(line);
  TEST_ASSERT_TRUE(same.points > 0 && wrote.points > 0);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_random_games);
  return UNITY_END();
}
