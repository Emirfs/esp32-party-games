// Same Mind rules, views and snapshots (docs/protocol.md).

#include <unity.h>

#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "../test_vampires/fake_host.h"
#include "games/same.h"

using Phase = SameMind::Phase;

void setUp() {}
void tearDown() {}

namespace {

PlayerMask firstN(int n) { return static_cast<PlayerMask>((1u << n) - 1); }

const char* setupWith(SameMind& g, PlayerMask players, const char* options = "{}") {
  json::Doc doc;
  TEST_ASSERT_TRUE(doc.parse(options, strlen(options)));
  return g.setup(players, doc.root());
}

const char* say(Game& g, int pid, const char* type, long long phaseId, const char* text) {
  char buf[512];
  snprintf(buf, sizeof buf, "{\"t\":\"%s\",\"phaseId\":%lld,\"text\":\"%s\"}", type, phaseId, text);
  json::Doc doc;
  if (!doc.parse(buf, strlen(buf))) return "test: bad json";
  return strcmp(type, "question") == 0 ? g.onAdmin(doc.root()) : g.onAction(pid, doc.root());
}

const char* answer(SameMind& g, int pid, const char* text) { return say(g, pid, "answer", g.phaseId(), text); }

void parse(json::Doc& doc, const std::string& text) {
  TEST_ASSERT_TRUE_MESSAGE(doc.parse(text.c_str(), text.size()), text.c_str());
}

void expectPhase(const SameMind& g, Phase p) { TEST_ASSERT_EQUAL(static_cast<int>(p), static_cast<int>(g.phase())); }

}  // namespace

void test_setup_and_options() {
  FakeHost host;
  SameMind g(host);
  TEST_ASSERT_EQUAL_STRING("too_few", setupWith(g, firstN(2)));
  TEST_ASSERT_NULL(setupWith(g, firstN(15)));
  TEST_ASSERT_EQUAL(8, g.rounds());
  TEST_ASSERT_EQUAL_UINT32(30000, host.timer);
  FakeHost h2;
  SameMind g2(h2);
  TEST_ASSERT_NULL(setupWith(g2, firstN(3), "{\"rounds\":15,\"writeSec\":120}"));
  TEST_ASSERT_EQUAL(15, g2.rounds());
  TEST_ASSERT_EQUAL_UINT32(120000, h2.timer);
  FakeHost h3;
  SameMind g3(h3);
  TEST_ASSERT_NULL(setupWith(g3, firstN(3), "{\"rounds\":2,\"writeSec\":14}"));
  TEST_ASSERT_EQUAL(8, g3.rounds());
  TEST_ASSERT_EQUAL_UINT32(30000, h3.timer);
  expectPhase(g3, Phase::Write);
}

void test_matching_answers_score() {
  FakeHost host;
  SameMind g(host);
  setupWith(g, firstN(5));
  TEST_ASSERT_NULL(answer(g, 0, "Elma"));
  TEST_ASSERT_NULL(answer(g, 1, "  elma! "));
  TEST_ASSERT_NULL(answer(g, 2, "Armut"));
  TEST_ASSERT_NULL(answer(g, 3, "ARMUT"));
  TEST_ASSERT_NULL(answer(g, 2, "ELMA"));  // changed before the reveal
  expectPhase(g, Phase::Write);
  TEST_ASSERT_NULL(answer(g, 4, "muz"));
  expectPhase(g, Phase::Reveal);
  // elma x3 (0, 1, 2) beats armut x1 and muz x1.
  TEST_ASSERT_EQUAL(0x7, g.scored());
  TEST_ASSERT_EQUAL(1, g.scoreOf(2));
  TEST_ASSERT_EQUAL(0, g.scoreOf(3));
  TEST_ASSERT_EQUAL(g.groupOf(0), g.groupOf(1));
  TEST_ASSERT_TRUE(g.groupOf(3) != g.groupOf(4));

  json::Doc doc;
  parse(doc, boardViewOf(g));
  const json::Value groups = doc.root()["groups"];
  TEST_ASSERT_EQUAL(3, static_cast<int>(groups.size()));
  TEST_ASSERT_EQUAL_STRING("Elma", groups[0]["answer"].str());  // biggest first, first writer's spelling
  TEST_ASSERT_TRUE(groups[0]["scored"].boolean(false));
  TEST_ASSERT_EQUAL(3, static_cast<int>(groups[0]["players"].size()));
  TEST_ASSERT_FALSE(groups[1]["scored"].boolean(true));
}

void test_ties_and_no_match() {
  FakeHost host;
  SameMind g(host);
  setupWith(g, firstN(4));
  answer(g, 0, "a");
  answer(g, 1, "a");
  answer(g, 2, "b");
  answer(g, 3, "B");
  TEST_ASSERT_EQUAL(0xF, g.scored());  // two groups of two both score
  host.fire(g);
  answer(g, 0, "a");
  answer(g, 1, "b");
  answer(g, 2, "c");
  answer(g, 3, "d");
  TEST_ASSERT_EQUAL(0, g.scored());  // nobody matched anyone
  host.fire(g);
  TEST_ASSERT_TRUE(host.fire(g));  // nobody answers: empty reveal
  expectPhase(g, Phase::Reveal);
  TEST_ASSERT_EQUAL(0, g.scored());
}

void test_answers_stay_hidden_until_reveal() {
  FakeHost host;
  SameMind g(host);
  setupWith(g, firstN(3));
  answer(g, 0, "secretword");
  for (int viewer = -1; viewer < 5; ++viewer) {
    const std::string v = viewer < 0 ? boardViewOf(g) : privateViewOf(g, viewer);
    TEST_ASSERT_EQUAL(viewer == 0, v.find("secretword") != std::string::npos);
  }
  json::Doc doc;
  parse(doc, boardViewOf(g));
  TEST_ASSERT_EQUAL(1, doc.root()["progress"]["done"].integer(-1));
}

void test_bad_text_and_messages() {
  FakeHost host;
  SameMind g(host);
  setupWith(g, firstN(3));
  TEST_ASSERT_EQUAL_STRING("bad_text", answer(g, 0, "   "));
  TEST_ASSERT_EQUAL_STRING("bad_text", answer(g, 0, "\\u0001\\u0002"));
  TEST_ASSERT_EQUAL_STRING("late", say(g, 0, "answer", g.phaseId() + 1, "x"));
  TEST_ASSERT_EQUAL_STRING("not_allowed", answer(g, 7, "x"));
  TEST_ASSERT_EQUAL_STRING("not_allowed", sendMsg(g, 0, "vote", g.phaseId(), 1));
  TEST_ASSERT_EQUAL_STRING("bad_msg", sendMsg(g, 0, "answer", g.phaseId(), 0, false));
  TEST_ASSERT_EQUAL_STRING("", g.answerOf(0));
  // Long answers are cut at 24 characters.
  TEST_ASSERT_NULL(answer(g, 0, "abcdefghijklmnopqrstuvwxyz0123"));
  TEST_ASSERT_EQUAL_STRING("abcdefghijklmnopqrstuvwx", g.answerOf(0));
  g.adminSkip();
  TEST_ASSERT_EQUAL_STRING("not_allowed", answer(g, 1, "late"));
}

void test_admin_question_restarts_the_round() {
  FakeHost host;
  SameMind g(host);
  setupWith(g, firstN(3));
  answer(g, 0, "a");
  const uint32_t before = g.phaseId();
  host.timer = 0;
  TEST_ASSERT_NULL(say(g, -1, "question", g.phaseId(), "  Name a  colour "));
  TEST_ASSERT_EQUAL_STRING("Name a colour", g.question());
  TEST_ASSERT_EQUAL_STRING("", g.answerOf(0));
  TEST_ASSERT_TRUE(g.phaseId() > before);
  TEST_ASSERT_EQUAL_UINT32(30000, host.timer);
  TEST_ASSERT_EQUAL_STRING("late", say(g, 0, "answer", before, "a"));
  TEST_ASSERT_EQUAL_STRING("bad_text", say(g, -1, "question", g.phaseId(), " "));
  json::Doc doc;
  parse(doc, privateViewOf(g, 1));
  TEST_ASSERT_EQUAL_STRING("Name a colour", doc.root()["question"].str());
  // The next round goes back to a built-in question.
  g.adminSkip();
  g.adminSkip();
  TEST_ASSERT_EQUAL_STRING("", g.question());
  g.adminSkip();
  TEST_ASSERT_EQUAL_STRING("not_allowed", say(g, -1, "question", g.phaseId(), "x"));  // reveal
}

void test_end_prompts_and_winners() {
  FakeHost host(3);
  SameMind g(host);
  setupWith(g, firstN(3), "{\"rounds\":15}");
  std::set<int> prompts;
  for (int r = 0; r < 15; ++r) {
    TEST_ASSERT_TRUE(prompts.insert(g.prompt()).second);
    TEST_ASSERT_TRUE(g.prompt() < SameMind::kPrompts);
    answer(g, 0, "x");
    answer(g, 1, "x");
    answer(g, 2, r < 2 ? "x" : "y");
    host.fire(g);
  }
  expectPhase(g, Phase::End);
  TEST_ASSERT_EQUAL(15, g.scoreOf(0));
  TEST_ASSERT_EQUAL(2, g.scoreOf(2));
  TEST_ASSERT_TRUE(g.won(0) && g.won(1));
  TEST_ASSERT_FALSE(g.won(2));
  TEST_ASSERT_EQUAL_STRING("not_allowed", g.adminSkip());
}

void test_save_load() {
  FakeHost host(5);
  SameMind g(host);
  setupWith(g, firstN(4));
  say(g, -1, "question", g.phaseId(), "Ünlü bir şehir");
  answer(g, 1, "İstanbul");
  const std::string blob = g.save();
  FakeHost host2;
  SameMind g2(host2);
  TEST_ASSERT_TRUE(g2.load(reinterpret_cast<const uint8_t*>(blob.data()), blob.size()));
  for (int p = -1; p < kMaxPlayers; ++p)
    TEST_ASSERT_EQUAL_STRING(privateViewOf(g, p).c_str(), privateViewOf(g2, p).c_str());
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(blob.data()), blob.size() - 1));
  std::string bad = blob;
  bad[0] = static_cast<char>(bad[0] + 1);  // another save version
  TEST_ASSERT_FALSE(g2.load(reinterpret_cast<const uint8_t*>(bad.data()), bad.size()));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_setup_and_options);
  RUN_TEST(test_matching_answers_score);
  RUN_TEST(test_ties_and_no_match);
  RUN_TEST(test_answers_stay_hidden_until_reveal);
  RUN_TEST(test_bad_text_and_messages);
  RUN_TEST(test_admin_question_restarts_the_round);
  RUN_TEST(test_end_prompts_and_winners);
  RUN_TEST(test_save_load);
  return UNITY_END();
}
