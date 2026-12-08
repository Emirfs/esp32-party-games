// Who's the Spy rules, views and snapshots (docs/protocol.md).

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

const char* ack(Spy& g, int pid) { return sendMsg(g, pid, "ack", g.phaseId(), 0, false); }
const char* vote(Spy& g, int pid, int target) { return sendMsg(g, pid, "vote", g.phaseId(), target); }
const char* guess(Spy& g, int pid, int word) { return sendMsg(g, pid, "act", g.phaseId(), word); }

void parse(json::Doc& doc, const std::string& text) {
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
}

bool hasKey(const json::Value& obj, const char* key) { return !obj[key].isNull(); }

// The role shown for `pid` in a view's players list, or nullptr if hidden.
const char* shownRole(const json::Value& view, int pid) {
  const json::Value players = view["players"];
  for (size_t i = 0; i < players.size(); ++i) {
    const json::Value p = players[i];
    if (p["pid"].integer(-1) == pid) return p["role"].isString() ? p["role"].str() : nullptr;
  }
  return nullptr;
}

void expectPhase(const Spy& g, Phase p) { TEST_ASSERT_EQUAL(static_cast<int>(p), static_cast<int>(g.phase())); }

// From the role card to the first vote.
void toVote(Spy& g) {
  TEST_ASSERT_NULL(g.adminSkip());  // role -> clues
  expectPhase(g, Phase::Clues);
  TEST_ASSERT_NULL(g.adminSkip());  // clues -> vote
  expectPhase(g, Phase::Vote);
}

// Every living player votes for `target`.
void everyoneVotes(Spy& g, int target) {
  const PlayerMask alive = g.aliveMask();
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(alive, p)) TEST_ASSERT_NULL(vote(g, p, target));
  expectPhase(g, Phase::Verdict);
}

int someCivilian(const Spy& g, int nth = 0) {
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(g.aliveMask(), p) && p != g.spy() && nth-- == 0) return p;
  return -1;
}

int wrongChoice(const Spy& g) {
  for (int i = 0; i < Spy::kGuessChoices; ++i)
    if (g.choice(i) != g.word()) return g.choice(i);
  return -1;
}

// Votes the spy out and enters the guess phase.
void catchSpy(FakeHost& host, Spy& g) {
  toVote(g);
  everyoneVotes(g, g.spy());
  TEST_ASSERT_EQUAL(g.spy(), g.outNow());
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::Guess);
}

}  // namespace

// ---------------------------------------------------------------- setup

void test_registry() {
  const GameInfo* info = games::find("spy");
  TEST_ASSERT_NOT_NULL(info);
  TEST_ASSERT_EQUAL(4, info->minPlayers);
  TEST_ASSERT_EQUAL(15, info->maxPlayers);
  FakeHost host;
  std::unique_ptr<Game> g = games::create("spy", host);
  TEST_ASSERT_NOT_NULL(g.get());
  TEST_ASSERT_EQUAL_STRING("spy", g->info().id);
}

void test_setup_rejects_player_counts() {
  FakeHost host;
  Spy g(host);
  TEST_ASSERT_EQUAL_STRING("too_few", setupWith(g, firstN(3)));
  TEST_ASSERT_EQUAL_STRING("bad_pid", setupWith(g, static_cast<PlayerMask>(1u << 15)));
  TEST_ASSERT_NULL(setupWith(g, firstN(4)));
  TEST_ASSERT_NULL(setupWith(g, firstN(15)));
  // Seats need not be contiguous.
  TEST_ASSERT_NULL(setupWith(g, static_cast<PlayerMask>(0x5055)));
  TEST_ASSERT_TRUE(hasPid(g.seated(), g.spy()));
}

void test_options_defaults_and_ranges() {
  struct Case {
    const char* options;
    bool spyKnowsCategory, lastGuess;
    int rounds, clueSec, voteSec;
  };
  const Case cases[] = {
      {"{}", true, true, 3, 180, 60},
      {"{\"spyKnowsCategory\":false,\"lastGuess\":false,\"rounds\":1,\"clueSec\":30,\"voteSec\":20}", false, false, 1, 30, 20},
      {"{\"rounds\":5,\"clueSec\":600,\"voteSec\":180}", true, true, 5, 600, 180},
      {"{\"rounds\":0,\"clueSec\":29,\"voteSec\":181}", true, true, 3, 180, 60},
      {"{\"rounds\":6,\"clueSec\":\"x\",\"voteSec\":2.5,\"lastGuess\":1}", true, true, 3, 180, 60},
  };
  for (const Case& c : cases) {
    FakeHost host;
    Spy g(host);
    TEST_ASSERT_NULL(setupWith(g, firstN(5), c.options));
    json::Doc doc;
    parse(doc, privateViewOf(g, 0));
    const json::Value o = doc.root()["options"];
    TEST_ASSERT_EQUAL_MESSAGE(c.spyKnowsCategory, o["spyKnowsCategory"].boolean(!c.spyKnowsCategory), c.options);
    TEST_ASSERT_EQUAL_MESSAGE(c.lastGuess, o["lastGuess"].boolean(!c.lastGuess), c.options);
    TEST_ASSERT_EQUAL_MESSAGE(c.rounds, o["rounds"].integer(-1), c.options);
    TEST_ASSERT_EQUAL_MESSAGE(c.clueSec, o["clueSec"].integer(-1), c.options);
    TEST_ASSERT_EQUAL_MESSAGE(c.voteSec, o["voteSec"].integer(-1), c.options);
    TEST_ASSERT_EQUAL(c.rounds, g.rounds());
    TEST_ASSERT_NULL(g.adminSkip());
    TEST_ASSERT_EQUAL_UINT32(c.clueSec * 1000u, host.timer);
    TEST_ASSERT_NULL(g.adminSkip());
    TEST_ASSERT_EQUAL_UINT32(c.voteSec * 1000u, host.timer);
  }
}

void test_deal_is_random_and_in_range() {
  std::set<int> spies, categories, words;
  for (uint64_t seed = 1; seed <= 300; ++seed) {
    FakeHost host(seed);
    Spy g(host);
    TEST_ASSERT_NULL(setupWith(g, firstN(5)));
    TEST_ASSERT_TRUE(hasPid(g.seated(), g.spy()));
    TEST_ASSERT_TRUE(g.category() >= 0 && g.category() < Spy::kCategories);
    TEST_ASSERT_TRUE(g.word() >= 0 && g.word() < Spy::kWordsPerCategory);
    spies.insert(g.spy());
    categories.insert(g.category());
    words.insert(g.word());
    expectPhase(g, Phase::Role);
    TEST_ASSERT_EQUAL_UINT32(Spy::kRoleMs, host.timer);
  }
  TEST_ASSERT_EQUAL(5, static_cast<int>(spies.size()));
  TEST_ASSERT_EQUAL(Spy::kCategories, static_cast<int>(categories.size()));
  TEST_ASSERT_EQUAL(Spy::kWordsPerCategory, static_cast<int>(words.size()));
}

// ---------------------------------------------------------------- phases

void test_role_phase_acks() {
  FakeHost host;
  Spy g(host);
  setupWith(g, firstN(5));
  host.offline = 1u << 4;  // an offline player is not waited for
  for (int p = 0; p < 3; ++p) {
    TEST_ASSERT_NULL(ack(g, p));
    expectPhase(g, Phase::Role);
  }
  TEST_ASSERT_NULL(ack(g, 0));  // a repeated ack changes nothing
  expectPhase(g, Phase::Role);
  json::Doc doc;
  parse(doc, privateViewOf(g, 0));
  TEST_ASSERT_TRUE(doc.root()["acked"].boolean(false));
  TEST_ASSERT_EQUAL(3, doc.root()["ackCount"].integer(-1));
  TEST_ASSERT_EQUAL(5, doc.root()["ackTotal"].integer(-1));
  const size_t buzzes = host.buzzes.size();
  TEST_ASSERT_NULL(ack(g, 3));
  expectPhase(g, Phase::Clues);
  TEST_ASSERT_EQUAL(static_cast<int>(buzzes + 1), static_cast<int>(host.buzzes.size()));
  TEST_ASSERT_EQUAL(static_cast<int>(firstN(5)), static_cast<int>(host.buzzes.back().players));
  TEST_ASSERT_EQUAL_STRING("not_allowed", ack(g, 4));

  // The role timer also starts the clues.
  FakeHost host2;
  Spy g2(host2);
  setupWith(g2, firstN(4));
  TEST_ASSERT_TRUE(host2.fire(g2));
  expectPhase(g2, Phase::Clues);
}

void test_clue_order() {
  for (uint64_t seed = 1; seed <= 40; ++seed) {
    FakeHost host(seed);
    Spy g(host);
    setupWith(g, static_cast<PlayerMask>(0x0D5B));  // pids 0 1 3 4 6 8 10 11
    g.adminSkip();
    json::Doc doc;
    parse(doc, boardViewOf(g));
    const json::Value clues = doc.root()["clues"];
    const int first = clues["first"].integer(-1);
    TEST_ASSERT_EQUAL(g.first(), first);
    TEST_ASSERT_TRUE(hasPid(g.aliveMask(), first));
    const json::Value order = clues["order"];
    TEST_ASSERT_EQUAL(8, static_cast<int>(order.size()));
    TEST_ASSERT_EQUAL(first, order[0].integer(-1));
    // Seat order, wrapping around after the highest pid.
    int wraps = 0;
    for (size_t i = 1; i < order.size(); ++i) {
      TEST_ASSERT_TRUE(hasPid(g.aliveMask(), order[i].integer(-1)));
      if (order[i].integer(-1) < order[i - 1].integer(-1)) ++wraps;
    }
    TEST_ASSERT_TRUE(wraps <= 1);
  }
}

void test_spy_caught_and_guesses_right() {
  FakeHost host(3);
  Spy g(host);
  setupWith(g, firstN(6));
  catchSpy(host, g);
  TEST_ASSERT_EQUAL_UINT32(Spy::kGuessMs, host.timer);
  std::set<int> choices;
  bool hasWord = false;
  for (int i = 0; i < Spy::kGuessChoices; ++i) {
    TEST_ASSERT_TRUE(g.choice(i) >= 0 && g.choice(i) < Spy::kWordsPerCategory);
    choices.insert(g.choice(i));
    hasWord = hasWord || g.choice(i) == g.word();
  }
  TEST_ASSERT_EQUAL(Spy::kGuessChoices, static_cast<int>(choices.size()));
  TEST_ASSERT_TRUE(hasWord);

  const int civ = someCivilian(g);
  TEST_ASSERT_EQUAL_STRING("not_allowed", guess(g, civ, g.word()));
  TEST_ASSERT_EQUAL_STRING("not_allowed", g.adminSkip());
  int notOffered = 0;
  while (choices.count(notOffered)) ++notOffered;
  TEST_ASSERT_EQUAL_STRING("bad_target", guess(g, g.spy(), notOffered));
  TEST_ASSERT_EQUAL_STRING("bad_target", guess(g, g.spy(), -1));
  expectPhase(g, Phase::Guess);

  TEST_ASSERT_NULL(guess(g, g.spy(), g.word()));
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(static_cast<int>(Winner::Spy), static_cast<int>(g.winner()));
  TEST_ASSERT_TRUE(g.finished());
  TEST_ASSERT_TRUE(g.won(g.spy()));
  TEST_ASSERT_FALSE(g.won(civ));
  TEST_ASSERT_EQUAL_UINT32(0, host.timer);
  TEST_ASSERT_EQUAL_STRING("not_allowed", g.adminSkip());
}

void test_spy_guesses_wrong_or_runs_out_of_time() {
  for (int mode = 0; mode < 2; ++mode) {
    FakeHost host(11);
    Spy g(host);
    setupWith(g, firstN(5));
    catchSpy(host, g);
    if (mode == 0) TEST_ASSERT_NULL(guess(g, g.spy(), wrongChoice(g)));
    else TEST_ASSERT_TRUE(host.fire(g));
    expectPhase(g, Phase::End);
    TEST_ASSERT_EQUAL(static_cast<int>(Winner::Civilians), static_cast<int>(g.winner()));
    TEST_ASSERT_FALSE(g.won(g.spy()));
    TEST_ASSERT_TRUE(g.won(someCivilian(g)));
    TEST_ASSERT_FALSE(g.won(14));  // not seated
    json::Doc doc;
    parse(doc, boardViewOf(g));
    TEST_ASSERT_EQUAL_STRING("civilians", doc.root()["winner"].str());
    TEST_ASSERT_EQUAL(mode == 0 ? wrongChoice(g) : -1, doc.root()["guess"]["pick"].integer(-9));
  }
}

void test_no_last_guess() {
  FakeHost host;
  Spy g(host);
  setupWith(g, firstN(5), "{\"lastGuess\":false}");
  toVote(g);
  everyoneVotes(g, g.spy());
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(static_cast<int>(Winner::Civilians), static_cast<int>(g.winner()));
  json::Doc doc;
  parse(doc, boardViewOf(g));
  TEST_ASSERT_FALSE(hasKey(doc.root(), "guess"));
}

void test_spy_survives_the_rounds() {
  FakeHost host(5);
  Spy g(host);
  setupWith(g, firstN(8), "{\"rounds\":2}");
  toVote(g);
  const int a = someCivilian(g);
  everyoneVotes(g, a);
  TEST_ASSERT_EQUAL(a, g.outNow());
  TEST_ASSERT_FALSE(hasPid(g.aliveMask(), a));
  json::Doc verdict;
  parse(verdict, boardViewOf(g));
  TEST_ASSERT_EQUAL(a, verdict.root()["tally"]["out"].integer(-9));
  TEST_ASSERT_EQUAL_STRING("civilian", verdict.root()["tally"]["role"].str());
  TEST_ASSERT_EQUAL_STRING("civilian", shownRole(verdict.root(), a));

  TEST_ASSERT_TRUE(host.fire(g));  // verdict -> round 2
  expectPhase(g, Phase::Clues);
  TEST_ASSERT_EQUAL(2, g.round());
  TEST_ASSERT_TRUE(g.first() != a);
  TEST_ASSERT_NULL(g.adminSkip());
  expectPhase(g, Phase::Vote);
  TEST_ASSERT_EQUAL_STRING("not_allowed", vote(g, a, g.spy()));  // out players do not vote
  TEST_ASSERT_EQUAL_STRING("bad_target", vote(g, g.spy(), a));   // nor can be voted for
  everyoneVotes(g, -1);
  TEST_ASSERT_EQUAL(-1, g.outNow());
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(static_cast<int>(Winner::Spy), static_cast<int>(g.winner()));
  TEST_ASSERT_TRUE(g.won(g.spy()));
}

void test_two_left_spy_wins() {
  FakeHost host(9);
  Spy g(host);
  setupWith(g, firstN(4), "{\"rounds\":5}");
  toVote(g);
  everyoneVotes(g, someCivilian(g));
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::Clues);  // 3 left: round 2
  TEST_ASSERT_NULL(g.adminSkip());
  everyoneVotes(g, someCivilian(g));
  TEST_ASSERT_EQUAL(2, countPids(g.aliveMask()));
  TEST_ASSERT_TRUE(host.fire(g));  // spy and one civilian left: the spy wins
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(static_cast<int>(Winner::Spy), static_cast<int>(g.winner()));
}

void test_runoff_and_nobody() {
  FakeHost host(21);
  Spy g(host);
  setupWith(g, firstN(6));
  toVote(g);
  const int a = someCivilian(g, 0);
  const int b = someCivilian(g, 1);
  // 3 votes each for a and b: tie -> runoff among a and b.
  int n = 0;
  for (int p = 0; p < 6; ++p) TEST_ASSERT_NULL(vote(g, p, n++ % 2 ? a : b));
  expectPhase(g, Phase::Verdict);
  TEST_ASSERT_TRUE(g.runoff());
  TEST_ASSERT_EQUAL(-1, g.outNow());
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::Vote);
  TEST_ASSERT_EQUAL(2, g.voteRound());
  TEST_ASSERT_EQUAL(static_cast<int>((1u << a) | (1u << b)), static_cast<int>(g.candidates()));
  TEST_ASSERT_EQUAL_STRING("bad_target", vote(g, 0, g.spy()));  // a and b are civilians
  // Still tied: nobody is out, round 1 is used up.
  n = 0;
  for (int p = 0; p < 6; ++p) TEST_ASSERT_NULL(vote(g, p, n++ % 2 ? a : b));
  TEST_ASSERT_FALSE(g.runoff());
  TEST_ASSERT_EQUAL(-1, g.outNow());
  TEST_ASSERT_EQUAL(6, countPids(g.aliveMask()));
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::Clues);
  TEST_ASSERT_EQUAL(2, g.round());

  // "Nobody" with as many votes as the leader: nobody is out.
  TEST_ASSERT_NULL(g.adminSkip());
  for (int p = 0; p < 6; ++p) TEST_ASSERT_NULL(vote(g, p, p < 3 ? -1 : a));
  TEST_ASSERT_EQUAL(-1, g.outNow());
  TEST_ASSERT_FALSE(g.runoff());
}

void test_vote_waits_only_for_online_players() {
  FakeHost host;
  Spy g(host);
  setupWith(g, firstN(5));
  toVote(g);
  host.offline = 1u << 0;
  for (int p = 1; p < 4; ++p) TEST_ASSERT_NULL(vote(g, p, -1));
  expectPhase(g, Phase::Vote);
  TEST_ASSERT_NULL(vote(g, 4, -1));
  expectPhase(g, Phase::Verdict);
}

// ---------------------------------------------------------------- views

void test_hidden_information() {
  for (int option = 0; option < 2; ++option) {
    for (uint64_t seed = 1; seed <= 10; ++seed) {
      FakeHost host(seed);
      Spy g(host);
      setupWith(g, firstN(7), option ? "{\"spyKnowsCategory\":false}" : "{}");
      for (int step = 0; step < 3; ++step) {  // role, clues, vote
        for (int me = 0; me < 7; ++me) {
          json::Doc doc;
          parse(doc, privateViewOf(g, me));
          const json::Value view = doc.root();
          const bool spy = me == g.spy();
          TEST_ASSERT_EQUAL_STRING(spy ? "spy" : "civilian", view["role"].str());
          for (int p = 0; p < 7; ++p) TEST_ASSERT_EQUAL(p == me, shownRole(view, p) != nullptr);
          const json::Value secret = view["secret"];
          TEST_ASSERT_TRUE(secret.isObject());
          TEST_ASSERT_EQUAL(!spy, hasKey(secret, "word"));
          TEST_ASSERT_EQUAL(!spy || option == 0, hasKey(secret, "category"));
          if (!spy) TEST_ASSERT_EQUAL(g.word(), secret["word"].integer(-1));
          TEST_ASSERT_FALSE(hasKey(view, "guess"));
        }
        json::Doc board;
        parse(board, boardViewOf(g));
        for (int p = 0; p < 7; ++p) TEST_ASSERT_NULL(shownRole(board.root(), p));
        TEST_ASSERT_FALSE(hasKey(board.root(), "secret"));
        json::Doc spec;
        parse(spec, privateViewOf(g, 12));
        TEST_ASSERT_FALSE(spec.root()["seated"].boolean(true));
        TEST_ASSERT_FALSE(hasKey(spec.root(), "secret"));
        TEST_ASSERT_FALSE(hasKey(spec.root(), "role"));
        for (int p = 0; p < 7; ++p) TEST_ASSERT_NULL(shownRole(spec.root(), p));
        g.adminSkip();
      }
    }
  }
}

void test_end_reveals_everything() {
  FakeHost host;
  Spy g(host);
  setupWith(g, firstN(5));
  catchSpy(host, g);
  TEST_ASSERT_NULL(guess(g, g.spy(), wrongChoice(g)));
  for (int viewer = -1; viewer < 6; ++viewer) {
    json::Doc doc;
    parse(doc, viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer));
    const json::Value v = doc.root();
    for (int p = 0; p < 5; ++p) TEST_ASSERT_NOT_NULL(shownRole(v, p));
    TEST_ASSERT_EQUAL_STRING("spy", shownRole(v, g.spy()));
    TEST_ASSERT_EQUAL(g.word(), v["secret"]["word"].integer(-1));
    TEST_ASSERT_EQUAL(g.category(), v["secret"]["category"].integer(-1));
    TEST_ASSERT_EQUAL_STRING("civilians", v["winner"].str());
  }
}

void test_late_and_bad_messages() {
  FakeHost host;
  Spy g(host);
  setupWith(g, firstN(5));
  const uint32_t roleId = g.phaseId();
  toVote(g);
  TEST_ASSERT_EQUAL_STRING("late", sendMsg(g, 0, "vote", roleId, 1));
  TEST_ASSERT_EQUAL_STRING("late", sendMsg(g, 0, "vote", g.phaseId() + 1, 1));
  TEST_ASSERT_EQUAL_STRING("bad_msg", sendMsg(g, 0, "vote", g.phaseId(), 0, false));
  TEST_ASSERT_EQUAL_STRING("bad_msg", sendMsg(g, 0, "dance", g.phaseId(), 1));
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendMsg(g, 0, "act", g.phaseId(), 1));
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendMsg(g, 11, "vote", g.phaseId(), 1));
  TEST_ASSERT_EQUAL_STRING("bad_target", vote(g, 0, 9));
  TEST_ASSERT_EQUAL_STRING("bad_target", vote(g, 0, -2));
  json::Doc doc;
  const char* text = "{\"t\":\"vote\",\"target\":1}";
  doc.parse(text, strlen(text));
  TEST_ASSERT_EQUAL_STRING("bad_msg", g.onAction(0, doc.root()));
  TEST_ASSERT_EQUAL(-2, g.voteOf(0));
}

// ---------------------------------------------------------------- snapshot

void test_save_load_round_trip() {
  FakeHost host(7);
  Spy g(host);
  setupWith(g, firstN(8), "{\"clueSec\":90}");
  toVote(g);
  TEST_ASSERT_NULL(vote(g, 0, 1));
  TEST_ASSERT_NULL(vote(g, 2, -1));
  const std::string blob = g.save();

  FakeHost host2(99);
  Spy g2(host2);
  TEST_ASSERT_TRUE(g2.load(reinterpret_cast<const uint8_t*>(blob.data()), blob.size()));
  expectPhase(g2, Phase::Vote);
  TEST_ASSERT_EQUAL_UINT32(g.phaseId(), g2.phaseId());
  TEST_ASSERT_EQUAL_UINT32(60000, host2.timer);
  for (int p = -1; p < kMaxPlayers; ++p)
    TEST_ASSERT_EQUAL_STRING(privateViewOf(g, p).c_str(), privateViewOf(g2, p).c_str());
  TEST_ASSERT_EQUAL_STRING(boardViewOf(g).c_str(), boardViewOf(g2).c_str());
  TEST_ASSERT_TRUE(blob == g2.save());
  TEST_ASSERT_EQUAL(1, g2.voteOf(0));

  // The resumed game goes on.
  for (int p = 0; p < 8; ++p)
    if (g2.voteOf(p) == -2) TEST_ASSERT_NULL(vote(g2, p, g2.spy()));
  expectPhase(g2, Phase::Verdict);
  host2.fire(g2);
  expectPhase(g2, Phase::Guess);

  // A snapshot taken in the guess phase keeps the choices.
  const std::string guessBlob = g2.save();
  FakeHost host3;
  Spy g3(host3);
  TEST_ASSERT_TRUE(g3.load(reinterpret_cast<const uint8_t*>(guessBlob.data()), guessBlob.size()));
  TEST_ASSERT_EQUAL_UINT32(Spy::kGuessMs, host3.timer);
  for (int i = 0; i < Spy::kGuessChoices; ++i) TEST_ASSERT_EQUAL(g2.choice(i), g3.choice(i));
  TEST_ASSERT_NULL(guess(g3, g3.spy(), g3.word()));
  TEST_ASSERT_EQUAL(static_cast<int>(Winner::Spy), static_cast<int>(g3.winner()));
}

void test_load_rejects_bad_blobs() {
  FakeHost host;
  Spy g(host);
  setupWith(g, firstN(5));
  const std::string blob = g.save();
  FakeHost host2;
  Spy g2(host2);
  const auto* data = reinterpret_cast<const uint8_t*>(blob.data());
  TEST_ASSERT_FALSE(g2.load(data, blob.size() - 1));
  TEST_ASSERT_FALSE(g2.load(data, 0));
  TEST_ASSERT_FALSE(g2.load(nullptr, blob.size()));
  std::string wrongVersion = blob;
  wrongVersion[0] = static_cast<char>(wrongVersion[0] + 1);
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(wrongVersion.data()), wrongVersion.size()));
  std::string wrongSize = blob;
  wrongSize[4] = static_cast<char>(wrongSize[4] + 1);
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(wrongSize.data()), wrongSize.size()));
  std::string longer = blob + "x";
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(longer.data()), longer.size()));
  TEST_ASSERT_EQUAL_UINT32(0, host2.timerSets);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_registry);
  RUN_TEST(test_setup_rejects_player_counts);
  RUN_TEST(test_options_defaults_and_ranges);
  RUN_TEST(test_deal_is_random_and_in_range);
  RUN_TEST(test_role_phase_acks);
  RUN_TEST(test_clue_order);
  RUN_TEST(test_spy_caught_and_guesses_right);
  RUN_TEST(test_spy_guesses_wrong_or_runs_out_of_time);
  RUN_TEST(test_no_last_guess);
  RUN_TEST(test_spy_survives_the_rounds);
  RUN_TEST(test_two_left_spy_wins);
  RUN_TEST(test_runoff_and_nobody);
  RUN_TEST(test_vote_waits_only_for_online_players);
  RUN_TEST(test_hidden_information);
  RUN_TEST(test_end_reveals_everything);
  RUN_TEST(test_late_and_bad_messages);
  RUN_TEST(test_save_load_round_trip);
  RUN_TEST(test_load_rejects_bad_blobs);
  return UNITY_END();
}
