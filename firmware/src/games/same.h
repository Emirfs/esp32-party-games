#pragma once

// Same Mind: rules in docs/design.md section 12, messages and views in
// docs/protocol.md. Each round the box asks for something ("Name a fruit"),
// everyone types a short answer, and everyone whose answer matches the most
// common one scores a point. Answers are matched by text::fold(), so case,
// Turkish letters and punctuation do not matter. Questions are built-in
// indexes (SAME_PROMPTS in web/src/i18n.ts) or typed by the admin.

#include <cstdint>
#include <type_traits>

#include "core/game.h"

class SameMind : public Game {
 public:
  enum class Phase : uint8_t { Write, Reveal, End };

  static constexpr GameInfo kInfo{"same", 3, 15};

  // Built-in questions: must match SAME_PROMPTS in web/src/i18n.ts.
  static constexpr int kPrompts = 40;
  static constexpr int kAnswerChars = 24;
  static constexpr int kQuestionChars = 80;
  static constexpr uint32_t kRevealMs = 15000;

  explicit SameMind(GameHost& host);

  const GameInfo& info() const override { return kInfo; }
  const char* setup(PlayerMask players, const json::Value& options) override;
  const char* onAction(int pid, const json::Value& msg) override;
  const char* onAdmin(const json::Value& msg) override;
  void onTimer() override;
  const char* adminSkip() override;
  void privateView(int pid, json::Writer& out) const override;
  void boardView(json::Writer& out) const override;
  bool finished() const override { return s_.phase == Phase::End; }
  bool won(int pid) const override;
  std::string save() const override;
  bool load(const uint8_t* data, size_t len) override;

  // Read-only state for tests and the bot simulator.
  Phase phase() const { return s_.phase; }
  uint32_t phaseId() const { return s_.phaseId; }
  int round() const { return s_.round; }
  int rounds() const { return s_.opt.rounds; }
  int prompt() const { return s_.prompt; }
  const char* question() const { return s_.question; }
  PlayerMask seated() const { return s_.seated; }
  PlayerMask scored() const { return s_.scored; }
  const char* answerOf(int pid) const { return s_.answer[pid]; }
  int groupOf(int pid) const { return s_.group[pid]; }
  int scoreOf(int pid) const { return s_.score[pid]; }

 private:
  struct Options {
    uint8_t rounds;
    uint16_t writeSec;
  };

  struct State {
    Options opt;
    Phase phase;
    uint8_t round;   // 1-based
    uint8_t prompt;  // built-in question index (ignored while question[0] != 0)
    uint64_t used;   // built-in questions asked so far
    uint32_t phaseId;
    PlayerMask seated;
    PlayerMask scored;  // reveal: who scored this round
    int8_t group[kMaxPlayers];  // reveal: answer group, -1 = no answer
    uint8_t score[kMaxPlayers];
    char question[kQuestionChars * 4 + 1];  // the admin's question, "" = built-in
    char answer[kMaxPlayers][kAnswerChars * 4 + 1];
  };
  static_assert(std::is_trivially_copyable<State>::value, "save() copies State as bytes");

  static constexpr uint32_t kSaveVersion = 1;

  void enter(Phase phase);
  uint32_t phaseMs() const;
  void startRound();
  void reveal();
  void advance();
  bool allAnswered() const;
  int topScore() const;
  void writeView(int viewer, json::Writer& w) const;

  State s_;
};
