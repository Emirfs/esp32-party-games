// Who's Most Likely rules, views and snapshots (docs/protocol.md).

#include <unity.h>

#include <cstring>
#include <set>
#include <string>

#include "../test_vampires/fake_host.h"
#include "games/likely.h"
#include "games/registry.h"

using Phase = Likely::Phase;

void setUp() {}
void tearDown() {}

namespace {

PlayerMask firstN(int n) { return static_cast<PlayerMask>((1u << n) - 1); }

const char* setupWith(Likely& g, PlayerMask players, const char* options = "{}") {
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options, strlen(options)));
  return g.setup(players, doc.root());
}

const char* vote(Likely& g, int pid, int target) { return sendMsg(g, pid, "vote", g.phaseId(), target); }

void parse(json::Doc& doc, const std::string& text) {
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
}

bool hasKey(const json::Value& obj, const char* key) { return !obj[key].isNull(); }

void expectPhase(const Likely& g, Phase p) { TEST_ASSERT_EQUAL(static_cast<int>(p), static_cast<int>(g.phase())); }

PlayerMask maskOf(const json::Value& arr) {
  PlayerMask m = 0;
  for (size_t i = 0; i < arr.size(); ++i) m |= static_cast<PlayerMask>(1u << arr[i].integer(0));
  return m;
}

// Players whose "score" key the view shows.
PlayerMask scoresShown(const json::Value& view) {
  PlayerMask m = 0;
  const json::Value players = view["players"];
  for (size_t i = 0; i < players.size(); ++i)
    if (hasKey(players[i], "score")) m |= static_cast<PlayerMask>(1u << players[i]["pid"].integer(0));
  return m;
}

}  // namespace

void test_registry() {
  const GameInfo* info = games::find("likely");
  TEST_ASSERT_NOT_NULL(info);
  TEST_ASSERT_EQUAL(3, info->minPlayers);
  TEST_ASSERT_EQUAL(15, info->maxPlayers);
  FakeHost host;
  TEST_ASSERT_NOT_NULL(games::create("likely", host).get());
}

void test_setup_and_options() {
  FakeHost host;
  Likely g(host);
  TEST_ASSERT_EQUAL_STRING("too_few", setupWith(g, firstN(2)));
  TEST_ASSERT_EQUAL_STRING("bad_pid", setupWith(g, static_cast<PlayerMask>(1u << 15)));
  TEST_ASSERT_NULL(setupWith(g, firstN(15)));

  struct Case {
    const char* options;
    bool openVotes;
    int rounds, voteSec;
  };
  const Case cases[] = {
      {"{}", false, 10, 30},
      {"{\"openVotes\":true,\"rounds\":3,\"voteSec\":10}", true, 3, 10},
      {"{\"rounds\":20,\"voteSec\":120}", false, 20, 120},
      {"{\"openVotes\":1,\"rounds\":2,\"voteSec\":9}", false, 10, 30},
      {"{\"rounds\":21,\"voteSec\":121}", false, 10, 30},
  };
  for (const Case& c : cases) {
    FakeHost h;
    Likely l(h);
    TEST_ASSERT_NULL(setupWith(l, firstN(3), c.options));
    json::Doc doc;
    parse(doc, privateViewOf(l, 0));
    const json::Value o = doc.root()["options"];
    TEST_ASSERT_EQUAL_MESSAGE(c.openVotes, o["openVotes"].boolean(!c.openVotes), c.options);
    TEST_ASSERT_EQUAL_MESSAGE(c.rounds, o["rounds"].integer(-1), c.options);
    TEST_ASSERT_EQUAL_MESSAGE(c.voteSec, o["voteSec"].integer(-1), c.options);
    TEST_ASSERT_EQUAL_UINT32(c.voteSec * 1000u, h.timer);
    expectPhase(l, Phase::Ask);
    TEST_ASSERT_EQUAL(1, l.round());
    TEST_ASSERT_EQUAL(1, static_cast<int>(h.buzzes.size()));
  }
}

void test_prompts_never_repeat() {
  for (uint64_t seed = 1; seed <= 20; ++seed) {
    FakeHost host(seed);
    Likely g(host);
    setupWith(g, firstN(3), "{\"rounds\":20}");
    std::set<int> seen;
    while (!g.finished()) {
      if (g.phase() == Phase::Ask) {
        TEST_ASSERT_TRUE(g.prompt() >= 0 && g.prompt() < Likely::kPrompts);
        TEST_ASSERT_TRUE(seen.insert(g.prompt()).second);
      }
      TEST_ASSERT_TRUE(host.fire(g));
    }
    TEST_ASSERT_EQUAL(20, static_cast<int>(seen.size()));
  }
}

void test_majority_scores() {
  FakeHost host;
  Likely g(host);
  setupWith(g, firstN(4));
  TEST_ASSERT_NULL(vote(g, 0, 1));
  TEST_ASSERT_NULL(vote(g, 1, 1));
  TEST_ASSERT_NULL(vote(g, 2, 3));
  TEST_ASSERT_NULL(vote(g, 0, 2));  // changed
  TEST_ASSERT_NULL(vote(g, 0, 1));  // and back
  expectPhase(g, Phase::Ask);
  TEST_ASSERT_NULL(vote(g, 3, 1));  // last vote reveals at once
  expectPhase(g, Phase::Reveal);
  TEST_ASSERT_EQUAL(1u << 1, g.top());
  TEST_ASSERT_EQUAL((1u << 0) | (1u << 1) | (1u << 3), g.scored());
  TEST_ASSERT_EQUAL(1, g.scoreOf(0));
  TEST_ASSERT_EQUAL(0, g.scoreOf(2));
  TEST_ASSERT_EQUAL_UINT32(Likely::kRevealMs, host.timer);

  json::Doc doc;
  parse(doc, boardViewOf(g));
  const json::Value counts = doc.root()["reveal"]["counts"];
  TEST_ASSERT_EQUAL(2, static_cast<int>(counts.size()));
  TEST_ASSERT_EQUAL(1, counts[0]["pid"].integer(-1));
  TEST_ASSERT_EQUAL(3, counts[0]["n"].integer(-1));
  TEST_ASSERT_EQUAL(1u << 1, maskOf(doc.root()["reveal"]["top"]));

  // A tie: everyone who picked either tied player scores.
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::Ask);
  TEST_ASSERT_EQUAL(2, g.round());
  vote(g, 0, 1);
  vote(g, 1, 2);
  vote(g, 2, 1);
  vote(g, 3, 2);
  TEST_ASSERT_EQUAL((1u << 1) | (1u << 2), g.top());
  TEST_ASSERT_EQUAL(static_cast<int>(firstN(4)), static_cast<int>(g.scored()));
  TEST_ASSERT_EQUAL(2, g.scoreOf(0));
  TEST_ASSERT_EQUAL(1, g.scoreOf(2));
}

void test_timer_offline_and_no_votes() {
  FakeHost host;
  Likely g(host);
  setupWith(g, firstN(4));
  host.offline = 1u << 3;
  vote(g, 0, 2);
  vote(g, 1, 2);
  expectPhase(g, Phase::Ask);
  TEST_ASSERT_NULL(vote(g, 2, 0));  // the offline player is not waited for
  expectPhase(g, Phase::Reveal);
  TEST_ASSERT_EQUAL(1u << 2, g.top());

  // Nobody votes: the timer reveals an empty round, nobody scores.
  host.fire(g);
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::Reveal);
  TEST_ASSERT_EQUAL(0, g.top());
  TEST_ASSERT_EQUAL(0, g.scored());

  // The admin may skip both phases.
  TEST_ASSERT_NULL(g.adminSkip());
  expectPhase(g, Phase::Ask);
  TEST_ASSERT_NULL(g.adminSkip());
  expectPhase(g, Phase::Reveal);
}

void test_end_and_winners() {
  FakeHost host;
  Likely g(host);
  setupWith(g, firstN(3), "{\"rounds\":3}");
  for (int r = 0; r < 3; ++r) {
    vote(g, 0, 2);
    vote(g, 1, 2);
    vote(g, 2, r == 0 ? 2 : 0);  // player 2 agrees only in round 1
    expectPhase(g, Phase::Reveal);
    host.fire(g);
  }
  expectPhase(g, Phase::End);
  TEST_ASSERT_TRUE(g.finished());
  TEST_ASSERT_EQUAL_UINT32(0, host.timer);
  TEST_ASSERT_EQUAL(3, g.scoreOf(0));
  TEST_ASSERT_EQUAL(1, g.scoreOf(2));
  TEST_ASSERT_TRUE(g.won(0));
  TEST_ASSERT_TRUE(g.won(1));
  TEST_ASSERT_FALSE(g.won(2));
  TEST_ASSERT_FALSE(g.won(5));
  TEST_ASSERT_EQUAL_STRING("not_allowed", g.adminSkip());
  json::Doc doc;
  parse(doc, boardViewOf(g));
  TEST_ASSERT_EQUAL(0x3, maskOf(doc.root()["winners"]));
  TEST_ASSERT_EQUAL(static_cast<int>(firstN(3)), static_cast<int>(scoresShown(doc.root())));

  // Nobody ever voted: nobody wins.
  FakeHost host2;
  Likely g2(host2);
  setupWith(g2, firstN(3), "{\"rounds\":3}");
  while (host2.fire(g2)) {
  }
  expectPhase(g2, Phase::End);
  for (int p = 0; p < 3; ++p) TEST_ASSERT_FALSE(g2.won(p));
}

void test_anonymous_votes_stay_anonymous() {
  FakeHost host;
  Likely g(host);
  setupWith(g, firstN(4));
  vote(g, 0, 1);
  vote(g, 1, 1);
  vote(g, 2, 3);
  for (int viewer = -1; viewer < 6; ++viewer) {  // asking: only my own vote
    json::Doc doc;
    parse(doc, viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer));
    const json::Value v = doc.root();
    const bool seated = viewer >= 0 && viewer < 4;
    TEST_ASSERT_EQUAL(seated, hasKey(v["vote"], "mine"));
    if (seated) TEST_ASSERT_EQUAL(g.voteOf(viewer), v["vote"]["mine"].integer(-9));
    TEST_ASSERT_EQUAL(3, v["vote"]["cast"].integer(-1));
    TEST_ASSERT_EQUAL(seated ? (1 << viewer) : 0, static_cast<int>(scoresShown(v)));
  }
  vote(g, 3, 1);
  expectPhase(g, Phase::Reveal);
  for (int viewer = -1; viewer < 6; ++viewer) {
    json::Doc doc;
    parse(doc, viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer));
    const json::Value v = doc.root();
    const bool seated = viewer >= 0 && viewer < 4;
    TEST_ASSERT_FALSE(hasKey(v["reveal"], "votes"));
    TEST_ASSERT_FALSE(hasKey(v["reveal"], "scored"));
    TEST_ASSERT_EQUAL(seated ? (1 << viewer) : 0, static_cast<int>(scoresShown(v)));
    TEST_ASSERT_EQUAL(seated, hasKey(v, "scoredMe"));
    if (seated) TEST_ASSERT_EQUAL(hasPid(g.scored(), viewer), v["scoredMe"].boolean(false));
  }
}

void test_open_votes_are_public() {
  FakeHost host;
  Likely g(host);
  setupWith(g, firstN(3), "{\"openVotes\":true}");
  vote(g, 0, 1);
  vote(g, 1, 1);
  vote(g, 2, 0);
  json::Doc doc;
  parse(doc, boardViewOf(g));
  const json::Value r = doc.root()["reveal"];
  TEST_ASSERT_EQUAL(3, static_cast<int>(r["votes"].size()));
  TEST_ASSERT_EQUAL(0x3, maskOf(r["scored"]));
  TEST_ASSERT_EQUAL(static_cast<int>(firstN(3)), static_cast<int>(scoresShown(doc.root())));
}

void test_bad_messages() {
  FakeHost host;
  Likely g(host);
  setupWith(g, firstN(3));
  const uint32_t id = g.phaseId();
  TEST_ASSERT_EQUAL_STRING("late", sendMsg(g, 0, "vote", id + 1, 1));
  TEST_ASSERT_EQUAL_STRING("bad_msg", sendMsg(g, 0, "dance", id, 1));
  TEST_ASSERT_EQUAL_STRING("bad_msg", sendMsg(g, 0, "vote", id, 0, false));
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendMsg(g, 0, "ack", id, 0, false));
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendMsg(g, 0, "act", id, 1));
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendMsg(g, 7, "vote", id, 1));
  TEST_ASSERT_EQUAL_STRING("bad_target", vote(g, 0, 7));
  TEST_ASSERT_EQUAL_STRING("bad_target", vote(g, 0, -1));
  TEST_ASSERT_EQUAL(-1, g.voteOf(0));
  g.adminSkip();
  TEST_ASSERT_EQUAL_STRING("not_allowed", vote(g, 0, 1));  // reveal
}

void test_save_load() {
  FakeHost host(5);
  Likely g(host);
  setupWith(g, firstN(5), "{\"rounds\":4}");
  vote(g, 0, 3);
  vote(g, 1, 4);
  const std::string blob = g.save();
  FakeHost host2(77);
  Likely g2(host2);
  TEST_ASSERT_TRUE(g2.load(reinterpret_cast<const uint8_t*>(blob.data()), blob.size()));
  TEST_ASSERT_EQUAL_UINT32(30000, host2.timer);
  for (int p = -1; p < kMaxPlayers; ++p)
    TEST_ASSERT_EQUAL_STRING(privateViewOf(g, p).c_str(), privateViewOf(g2, p).c_str());
  TEST_ASSERT_TRUE(blob == g2.save());
  TEST_ASSERT_EQUAL(g.usedPrompts(), g2.usedPrompts());

  const auto* data = reinterpret_cast<const uint8_t*>(blob.data());
  TEST_ASSERT_FALSE(g2.load(data, blob.size() - 1));
  TEST_ASSERT_FALSE(g2.load(nullptr, blob.size()));
  std::string wrongVersion = blob;
  wrongVersion[0] = static_cast<char>(wrongVersion[0] + 1);
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(wrongVersion.data()), wrongVersion.size()));
  std::string longer = blob + "x";
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(longer.data()), longer.size()));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_registry);
  RUN_TEST(test_setup_and_options);
  RUN_TEST(test_prompts_never_repeat);
  RUN_TEST(test_majority_scores);
  RUN_TEST(test_timer_offline_and_no_votes);
  RUN_TEST(test_end_and_winners);
  RUN_TEST(test_anonymous_votes_stay_anonymous);
  RUN_TEST(test_open_votes_are_public);
  RUN_TEST(test_bad_messages);
  RUN_TEST(test_save_load);
  return UNITY_END();
}
