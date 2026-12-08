// Impostor Word, the Spy variant where the odd one out gets a similar word and
// does not know it (docs/protocol.md). The shared rules (clues, votes, runoff,
// rounds) are covered by test_spy and the bot simulator.

#include <unity.h>

#include <cstring>
#include <set>
#include <string>

#include "../test_vampires/fake_host.h"
#include "games/registry.h"
#include "games/spy.h"

using Phase = Spy::Phase;
using Winner = Spy::Winner;

void setUp() {}
void tearDown() {}

namespace {

PlayerMask firstN(int n) { return static_cast<PlayerMask>((1u << n) - 1); }

const char* setupWith(Spy& g, PlayerMask players, const char* options = "{}") {
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options, strlen(options)));
  return g.setup(players, doc.root());
}

const char* vote(Spy& g, int pid, int target) { return sendMsg(g, pid, "vote", g.phaseId(), target); }

void parse(json::Doc& doc, const std::string& text) {
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
}

bool hasKey(const json::Value& obj, const char* key) { return !obj[key].isNull(); }

const char* shownRole(const json::Value& view, int pid) {
  const json::Value players = view["players"];
  for (size_t i = 0; i < players.size(); ++i)
    if (players[i]["pid"].integer(-1) == pid) return players[i]["role"].isString() ? players[i]["role"].str() : nullptr;
  return nullptr;
}

void expectPhase(const Spy& g, Phase p) { TEST_ASSERT_EQUAL(static_cast<int>(p), static_cast<int>(g.phase())); }

void everyoneVotes(Spy& g, int target) {
  const PlayerMask alive = g.aliveMask();
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(alive, p)) TEST_ASSERT_NULL(vote(g, p, target));
  expectPhase(g, Phase::Verdict);
}

int someCivilian(const Spy& g) {
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(g.aliveMask(), p) && p != g.spy()) return p;
  return -1;
}

}  // namespace

void test_registry() {
  const GameInfo* info = games::find("impostor");
  TEST_ASSERT_NOT_NULL(info);
  TEST_ASSERT_EQUAL(4, info->minPlayers);
  FakeHost host;
  std::unique_ptr<Game> g = games::create("impostor", host);
  TEST_ASSERT_NOT_NULL(g.get());
  TEST_ASSERT_EQUAL_STRING("impostor", g->info().id);
  TEST_ASSERT_EQUAL_STRING("spy", games::create("spy", host)->info().id);
}

void test_deal() {
  std::set<int> pairs, sides;
  for (uint64_t seed = 1; seed <= 300; ++seed) {
    FakeHost host(seed);
    Spy g(host, Spy::Variant::Impostor);
    TEST_ASSERT_NULL(setupWith(g, firstN(5), "{\"lastGuess\":true,\"spyKnowsCategory\":true}"));
    TEST_ASSERT_TRUE(g.category() >= 0 && g.category() < Spy::kPairs);
    TEST_ASSERT_TRUE(g.word() == 0 || g.word() == 1);
    pairs.insert(g.category());
    sides.insert(g.word());
  }
  TEST_ASSERT_EQUAL(Spy::kPairs, static_cast<int>(pairs.size()));
  TEST_ASSERT_EQUAL(2, static_cast<int>(sides.size()));
}

void test_everyone_sees_only_a_word() {
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    FakeHost host(seed);
    Spy g(host, Spy::Variant::Impostor);
    setupWith(g, firstN(6));
    for (int step = 0; step < 3; ++step) {  // role, clues, vote
      for (int me = 0; me < 6; ++me) {
        json::Doc doc;
        parse(doc, privateViewOf(g, me));
        const json::Value v = doc.root();
        // No role anywhere, not even my own: the impostor does not know.
        TEST_ASSERT_FALSE(hasKey(v, "role"));
        for (int p = 0; p < 6; ++p) TEST_ASSERT_NULL(shownRole(v, p));
        const json::Value secret = v["secret"];
        TEST_ASSERT_EQUAL(g.category(), secret["pair"].integer(-1));
        const int side = me == g.spy() ? 1 - g.word() : g.word();
        TEST_ASSERT_EQUAL(side, secret["side"].integer(-1));
        TEST_ASSERT_FALSE(hasKey(secret, "category"));
        TEST_ASSERT_FALSE(hasKey(secret, "word"));
        TEST_ASSERT_FALSE(hasKey(v["options"], "lastGuess"));
        TEST_ASSERT_FALSE(hasKey(v["options"], "spyKnowsCategory"));
      }
      json::Doc board;
      parse(board, boardViewOf(g));
      TEST_ASSERT_FALSE(hasKey(board.root(), "secret"));
      g.adminSkip();
    }
  }
}

void test_caught_impostor_has_no_guess() {
  FakeHost host(4);
  Spy g(host, Spy::Variant::Impostor);
  setupWith(g, firstN(5), "{\"lastGuess\":true}");
  g.adminSkip();
  g.adminSkip();
  everyoneVotes(g, g.spy());
  json::Doc verdict;
  parse(verdict, boardViewOf(g));
  TEST_ASSERT_EQUAL_STRING("impostor", verdict.root()["tally"]["role"].str());
  TEST_ASSERT_EQUAL_STRING("impostor", shownRole(verdict.root(), g.spy()));
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(static_cast<int>(Winner::Civilians), static_cast<int>(g.winner()));
  TEST_ASSERT_FALSE(g.won(g.spy()));
  TEST_ASSERT_TRUE(g.won(someCivilian(g)));
  for (int viewer = -1; viewer < 5; ++viewer) {
    json::Doc doc;
    parse(doc, viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer));
    const json::Value v = doc.root();
    TEST_ASSERT_EQUAL_STRING("civilians", v["winner"].str());
    TEST_ASSERT_EQUAL(g.category(), v["secret"]["pair"].integer(-1));
    TEST_ASSERT_EQUAL(g.word(), v["secret"]["side"].integer(-1));  // the civilians' word
    TEST_ASSERT_FALSE(hasKey(v, "guess"));
    for (int p = 0; p < 5; ++p) TEST_ASSERT_NOT_NULL(shownRole(v, p));
  }
}

void test_impostor_survives() {
  FakeHost host(8);
  Spy g(host, Spy::Variant::Impostor);
  setupWith(g, firstN(6), "{\"rounds\":1}");
  g.adminSkip();
  g.adminSkip();
  const int a = someCivilian(g);
  everyoneVotes(g, a);
  // The voted-out civilian now learns they were a civilian; the others still do not.
  json::Doc mine;
  parse(mine, privateViewOf(g, a));
  TEST_ASSERT_EQUAL_STRING("civilian", mine.root()["role"].str());
  json::Doc other;
  parse(other, privateViewOf(g, g.spy()));
  TEST_ASSERT_FALSE(hasKey(other.root(), "role"));
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(static_cast<int>(Winner::Spy), static_cast<int>(g.winner()));
  json::Doc doc;
  parse(doc, boardViewOf(g));
  TEST_ASSERT_EQUAL_STRING("impostor", doc.root()["winner"].str());
}

void test_snapshots_keep_the_variant_rules() {
  FakeHost host(3);
  Spy g(host, Spy::Variant::Impostor);
  setupWith(g, firstN(5));
  g.adminSkip();
  const std::string blob = g.save();
  FakeHost host2;
  Spy g2(host2, Spy::Variant::Impostor);
  TEST_ASSERT_TRUE(g2.load(reinterpret_cast<const uint8_t*>(blob.data()), blob.size()));
  for (int p = -1; p < kMaxPlayers; ++p)
    TEST_ASSERT_EQUAL_STRING(privateViewOf(g, p).c_str(), privateViewOf(g2, p).c_str());
  // A Who's the Spy snapshot (last guess on by default) is refused.
  FakeHost host3(11);
  Spy spy(host3);
  setupWith(spy, firstN(5));
  const std::string spyBlob = spy.save();
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(spyBlob.data()), spyBlob.size()));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_registry);
  RUN_TEST(test_deal);
  RUN_TEST(test_everyone_sees_only_a_word);
  RUN_TEST(test_caught_impostor_has_no_guess);
  RUN_TEST(test_impostor_survives);
  RUN_TEST(test_snapshots_keep_the_variant_rules);
  return UNITY_END();
}
