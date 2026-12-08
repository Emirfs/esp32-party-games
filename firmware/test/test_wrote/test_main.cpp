// Who Wrote It rules, views and snapshots (docs/protocol.md).

#include <unity.h>

#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "../test_vampires/fake_host.h"
#include "games/wrote.h"

using Phase = WhoWrote::Phase;

void setUp() {}
void tearDown() {}

namespace {

PlayerMask firstN(int n) { return static_cast<PlayerMask>((1u << n) - 1); }

const char* setupWith(WhoWrote& g, PlayerMask players, const char* options = "{}") {
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options, strlen(options)));
  return g.setup(players, doc.root());
}

const char* sendJson(Game& g, int pid, const std::string& text, bool admin = false) {
  json::Doc doc;
  if (!doc.parse(text.c_str(), text.size())) return "test: bad json";
  return admin ? g.onAdmin(doc.root()) : g.onAction(pid, doc.root());
}

const char* answer(WhoWrote& g, int pid, const char* text) {
  return sendJson(g, pid, "{\"t\":\"answer\",\"phaseId\":" + std::to_string(g.phaseId()) + ",\"text\":\"" + text + "\"}");
}

const char* guess(WhoWrote& g, int pid, int k, int target) {
  return sendJson(g, pid,
                  "{\"t\":\"act\",\"phaseId\":" + std::to_string(g.phaseId()) + ",\"answer\":" + std::to_string(k) +
                      ",\"target\":" + std::to_string(target) + "}");
}

void parse(json::Doc& doc, const std::string& text) {
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
}

void expectPhase(const WhoWrote& g, Phase p) { TEST_ASSERT_EQUAL(static_cast<int>(p), static_cast<int>(g.phase())); }

// Everyone writes "answer <pid>".
void everyoneWrites(WhoWrote& g, int n) {
  for (int p = 0; p < n; ++p) {
    char buf[16];
    snprintf(buf, sizeof buf, "answer %d", p);
    TEST_ASSERT_NULL(answer(g, p, buf));
  }
}

int kOf(const WhoWrote& g, int author) {
  for (int k = 0; k < g.count(); ++k)
    if (g.authorOf(k) == author) return k;
  return -1;
}

}  // namespace

void test_setup_and_options() {
  FakeHost host;
  WhoWrote g(host);
  TEST_ASSERT_EQUAL_STRING("too_few", setupWith(g, firstN(3)));
  TEST_ASSERT_EQUAL_STRING("too_many", setupWith(g, firstN(13)));
  TEST_ASSERT_NULL(setupWith(g, firstN(12)));
  TEST_ASSERT_EQUAL(5, g.rounds());
  TEST_ASSERT_EQUAL_UINT32(60000, host.timer);
  FakeHost h2;
  WhoWrote g2(h2);
  TEST_ASSERT_NULL(setupWith(g2, firstN(4), "{\"rounds\":10,\"writeSec\":20,\"guessSec\":180}"));
  TEST_ASSERT_EQUAL(10, g2.rounds());
  TEST_ASSERT_EQUAL_UINT32(20000, h2.timer);
  everyoneWrites(g2, 4);
  TEST_ASSERT_EQUAL_UINT32(180000, h2.timer);
}

void test_full_round() {
  FakeHost host(7);
  WhoWrote g(host);
  setupWith(g, firstN(4));
  everyoneWrites(g, 4);
  expectPhase(g, Phase::Guess);
  TEST_ASSERT_EQUAL(4, g.count());
  std::set<int> authors;
  for (int k = 0; k < 4; ++k) authors.insert(g.authorOf(k));
  TEST_ASSERT_EQUAL(4, static_cast<int>(authors.size()));

  // Player 0 guesses everything right, player 1 everything wrong.
  for (int a = 1; a < 4; ++a) TEST_ASSERT_NULL(guess(g, 0, kOf(g, a), a));
  TEST_ASSERT_EQUAL_STRING("bad_target", guess(g, 0, kOf(g, 0), 1));   // own answer
  TEST_ASSERT_EQUAL_STRING("bad_target", guess(g, 0, kOf(g, 1), 0));   // myself as author
  TEST_ASSERT_EQUAL_STRING("bad_target", guess(g, 0, 9, 1));           // no such answer
  TEST_ASSERT_EQUAL_STRING("bad_target", guess(g, 0, kOf(g, 1), 11));  // not in the game
  TEST_ASSERT_NULL(guess(g, 1, kOf(g, 0), 2));
  TEST_ASSERT_NULL(guess(g, 1, kOf(g, 2), 3));
  TEST_ASSERT_NULL(guess(g, 1, kOf(g, 3), 0));
  TEST_ASSERT_NULL(guess(g, 2, kOf(g, 0), 0));
  TEST_ASSERT_NULL(guess(g, 2, kOf(g, 1), 3));
  TEST_ASSERT_NULL(guess(g, 2, kOf(g, 3), 1));
  expectPhase(g, Phase::Guess);
  TEST_ASSERT_NULL(guess(g, 3, kOf(g, 0), 1));
  TEST_ASSERT_NULL(guess(g, 3, kOf(g, 1), 1));
  TEST_ASSERT_NULL(guess(g, 3, kOf(g, 1), 0));  // changed
  TEST_ASSERT_NULL(guess(g, 3, kOf(g, 2), 2));  // the last guess reveals
  expectPhase(g, Phase::Reveal);
  TEST_ASSERT_EQUAL(3, g.correctOf(0));
  TEST_ASSERT_EQUAL(0, g.correctOf(1));
  TEST_ASSERT_EQUAL(1, g.correctOf(2));
  TEST_ASSERT_EQUAL(1, g.correctOf(3));
  TEST_ASSERT_EQUAL(3, g.scoreOf(0));

  json::Doc doc;
  parse(doc, boardViewOf(g));
  const json::Value answers = doc.root()["answers"];
  TEST_ASSERT_EQUAL(4, static_cast<int>(answers.size()));
  for (size_t i = 0; i < answers.size(); ++i) {
    const int author = answers[i]["author"].integer(-1);
    char want[16];
    snprintf(want, sizeof want, "answer %d", author);
    TEST_ASSERT_EQUAL_STRING(want, answers[i]["text"].str());
  }
}

void test_guessing_views_hide_authors() {
  FakeHost host(9);
  WhoWrote g(host);
  setupWith(g, firstN(5));
  everyoneWrites(g, 5);
  guess(g, 2, kOf(g, 4), 3);
  for (int viewer = -1; viewer < 7; ++viewer) {
    json::Doc doc;
    parse(doc, viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer));
    const json::Value answers = doc.root()["answers"];
    TEST_ASSERT_EQUAL(5, static_cast<int>(answers.size()));
    for (size_t i = 0; i < answers.size(); ++i) {
      const json::Value a = answers[i];
      const int k = a["k"].integer(-1);
      TEST_ASSERT_TRUE(a["author"].isNull());
      TEST_ASSERT_TRUE(a["right"].isNull());
      const bool mine = viewer >= 0 && viewer < 5 && g.authorOf(k) == viewer;
      TEST_ASSERT_EQUAL(mine, a["mine"].boolean(false));
      if (viewer >= 0 && viewer < 5 && !mine) TEST_ASSERT_EQUAL(g.guessOf(viewer, k), a["guess"].integer(-9));
      else TEST_ASSERT_TRUE(a["guess"].isNull());
    }
  }
}

void test_too_few_answers_skip_guessing() {
  FakeHost host;
  WhoWrote g(host);
  setupWith(g, firstN(4));
  answer(g, 2, "only me");
  TEST_ASSERT_TRUE(host.fire(g));
  expectPhase(g, Phase::Reveal);  // one answer: nothing to guess
  TEST_ASSERT_EQUAL(1, g.count());
  host.fire(g);
  TEST_ASSERT_TRUE(host.fire(g));  // nobody writes
  expectPhase(g, Phase::Reveal);
  TEST_ASSERT_EQUAL(0, g.count());
}

void test_offline_players_and_writers_only_guess_others() {
  FakeHost host;
  WhoWrote g(host);
  setupWith(g, firstN(4));
  host.offline = 1u << 3;
  answer(g, 0, "a");
  answer(g, 1, "b");
  answer(g, 2, "c");  // 3 is offline: not waited for
  expectPhase(g, Phase::Guess);
  TEST_ASSERT_EQUAL(3, g.count());
  for (int p = 0; p < 3; ++p)
    for (int a = 0; a < 3; ++a)
      if (a != p) TEST_ASSERT_NULL(guess(g, p, kOf(g, a), a));
  expectPhase(g, Phase::Reveal);
  TEST_ASSERT_EQUAL(2, g.correctOf(0));
}

void test_admin_question_and_bad_messages() {
  FakeHost host;
  WhoWrote g(host);
  setupWith(g, firstN(4));
  answer(g, 0, "x");
  const std::string q = "{\"t\":\"question\",\"phaseId\":" + std::to_string(g.phaseId()) + ",\"text\":\"Your favourite song?\"}";
  TEST_ASSERT_NULL(sendJson(g, -1, q, true));
  TEST_ASSERT_EQUAL_STRING("Your favourite song?", g.question());
  TEST_ASSERT_EQUAL_STRING("", g.answerOf(0));
  TEST_ASSERT_EQUAL_STRING("late", sendJson(g, -1, q, true));
  TEST_ASSERT_EQUAL_STRING("bad_text", answer(g, 0, "  "));
  TEST_ASSERT_EQUAL_STRING("not_allowed", guess(g, 0, 0, 1));  // not guessing yet
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendMsg(g, 0, "vote", g.phaseId(), 1));
  TEST_ASSERT_EQUAL_STRING("bad_msg", sendJson(g, 0, "{\"t\":\"act\",\"phaseId\":" + std::to_string(g.phaseId()) + "}"));
  everyoneWrites(g, 4);
  TEST_ASSERT_EQUAL_STRING("not_allowed", answer(g, 0, "too late"));
  const std::string q2 = "{\"t\":\"question\",\"phaseId\":" + std::to_string(g.phaseId()) + ",\"text\":\"x\"}";
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendJson(g, -1, q2, true));
}

void test_end_and_save_load() {
  FakeHost host(3);
  WhoWrote g(host);
  setupWith(g, firstN(4), "{\"rounds\":3}");
  std::set<int> prompts;
  for (int r = 0; r < 3; ++r) {
    TEST_ASSERT_TRUE(prompts.insert(g.prompt()).second);
    everyoneWrites(g, 4);
    for (int a = 1; a < 4; ++a) guess(g, 0, kOf(g, a), a);  // player 0 always right
    if (r == 1) {  // a power cut while guessing
      const std::string blob = g.save();
      FakeHost h2;
      WhoWrote g2(h2);
      TEST_ASSERT_TRUE(g2.load(reinterpret_cast<const uint8_t*>(blob.data()), blob.size()));
      for (int p = -1; p < kMaxPlayers; ++p)
        TEST_ASSERT_EQUAL_STRING(privateViewOf(g, p).c_str(), privateViewOf(g2, p).c_str());
      TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(blob.data()), blob.size() - 1));
    }
    TEST_ASSERT_TRUE(host.fire(g));  // guess timer
    expectPhase(g, Phase::Reveal);
    host.fire(g);
  }
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(9, g.scoreOf(0));
  TEST_ASSERT_TRUE(g.won(0));
  TEST_ASSERT_FALSE(g.won(1));
  json::Doc doc;
  parse(doc, boardViewOf(g));
  TEST_ASSERT_EQUAL(1, static_cast<int>(doc.root()["winners"].size()));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_setup_and_options);
  RUN_TEST(test_full_round);
  RUN_TEST(test_guessing_views_hide_authors);
  RUN_TEST(test_too_few_answers_skip_guessing);
  RUN_TEST(test_offline_players_and_writers_only_guess_others);
  RUN_TEST(test_admin_question_and_bad_messages);
  RUN_TEST(test_end_and_save_load);
  return UNITY_END();
}
