#pragma once

// Who Wrote It: rules in docs/design.md section 13, messages and views in
// docs/protocol.md. Each round everyone answers a question in writing; the box
// shows the answers shuffled and without names, everyone guesses who wrote
// each one, and every right guess scores a point. Questions are built-in
// indexes (WROTE_PROMPTS in web/src/i18n.ts) or typed by the admin.

#include <cstdint>
#include <type_traits>

#include "core/game.h"

class WhoWrote : public Game {
 public:
  enum class Phase : uint8_t { Write, Guess, Reveal, End };

  static constexpr GameInfo kInfo{"wrote", 4, 12};

  // Built-in questions: must match WROTE_PROMPTS in web/src/i18n.ts.
  static constexpr int kPrompts = 30;
  static_assert(kPrompts <= 32, "used is a 32-bit mask");
  static constexpr int kAnswerChars = 40;
  static constexpr int kQuestionChars = 80;
  static constexpr uint32_t kRevealMs = 20000;

  explicit WhoWrote(GameHost& host);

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
  int count() const { return s_.count; }        // answers being guessed
  int authorOf(int k) const { return s_.order[k]; }
  int guessOf(int pid, int k) const { return s_.guess[pid][k]; }
  const char* answerOf(int pid) const { return s_.answer[pid]; }
  int correctOf(int pid) const { return s_.correct[pid]; }
  int scoreOf(int pid) const { return s_.score[pid]; }

 private:
  struct Options {
    uint8_t rounds;
    uint16_t writeSec;
    uint16_t guessSec;
  };

  struct State {
    Options opt;
    Phase phase;
    uint8_t round;   // 1-based
    uint8_t prompt;  // built-in question index (ignored while question[0] != 0)
    uint8_t count;   // guess/reveal: answers shown
    uint32_t used;   // built-in questions asked so far
    uint32_t phaseId;
    PlayerMask seated;
    int8_t order[kMaxPlayers];               // guess/reveal: author pid of answer k
    int8_t guess[kMaxPlayers][kMaxPlayers];  // [guesser][k] = guessed author, -1 = none
    uint8_t correct[kMaxPlayers];            // reveal: right guesses this round
    uint8_t score[kMaxPlayers];
    char question[kQuestionChars * 4 + 1];  // the admin's question, "" = built-in
    char answer[kMaxPlayers][kAnswerChars * 4 + 1];
  };
  static_assert(std::is_trivially_copyable<State>::value, "save() copies State as bytes");

  static constexpr uint32_t kSaveVersion = 1;

  void enter(Phase phase);
  uint32_t phaseMs() const;
  void startRound();
  void endWrite();
  void reveal();
  void advance();
  bool allAnswered() const;
  bool allGuessed() const;
  int topScore() const;
  void writeView(int viewer, json::Writer& w) const;

  State s_;
};
