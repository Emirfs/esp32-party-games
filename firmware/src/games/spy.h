#pragma once

// Who's the Spy: rules in docs/design.md section 9, messages and views in
// docs/protocol.md. Everyone but the spy gets the same secret word; the box
// only knows words by index (category, word), the phones translate them
// (SPY_WORDS in web/src/i18n.ts). All state is indexed by pid and kept in one
// trivially copyable struct, like Vampires.

#include <cstdint>
#include <type_traits>

#include "core/game.h"

class Spy : public Game {
 public:
  enum class Role : uint8_t { Civilian, Spy };
  enum class Phase : uint8_t { Role, Clues, Vote, Verdict, Guess, End };
  enum class Winner : uint8_t { None, Civilians, Spy };

  static constexpr GameInfo kInfo{"spy", 4, 15};

  // Word table shape: must match SPY_WORDS in web/src/i18n.ts (both languages).
  static constexpr int kCategories = 6;
  static constexpr int kWordsPerCategory = 12;
  // Words the caught spy chooses from (the secret word among them).
  static constexpr int kGuessChoices = 8;

  // Phase timers (ms). Clues and vote come from the options.
  static constexpr uint32_t kRoleMs = 90000;
  static constexpr uint32_t kVerdictMs = 8000;
  static constexpr uint32_t kGuessMs = 30000;

  explicit Spy(GameHost& host);

  const GameInfo& info() const override { return kInfo; }
  const char* setup(PlayerMask players, const json::Value& options) override;
  const char* onAction(int pid, const json::Value& msg) override;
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
  Winner winner() const { return s_.winner; }
  PlayerMask seated() const { return s_.seated; }
  PlayerMask aliveMask() const { return s_.alive; }
  int spy() const { return s_.spy; }
  int category() const { return s_.category; }
  int word() const { return s_.word; }
  int first() const { return s_.first; }
  int voteOf(int pid) const { return s_.vote[pid]; }
  int outNow() const { return s_.outNow; }
  bool runoff() const { return s_.runoff; }
  int voteRound() const { return s_.voteRound; }
  PlayerMask candidates() const { return s_.candidates; }
  int choice(int i) const { return s_.choices[i]; }
  int guess() const { return s_.guess; }

 private:
  struct Options {
    bool spyKnowsCategory;
    bool lastGuess;
    uint8_t rounds;
    uint16_t clueSec;
    uint16_t voteSec;
  };

  struct State {
    Options opt;
    Phase phase;
    Winner winner;
    bool runoff;        // verdict: round 1 was tied, round 2 follows
    uint8_t voteRound;  // 1, or 2 for the runoff among the tied
    uint8_t round;      // clue round, 1-based
    uint8_t category;
    uint8_t word;
    int8_t spy;     // pid
    int8_t first;   // pid who gives the first clue this round
    int8_t outNow;  // this verdict's voted-out player, -1 = nobody
    int8_t guess;   // spy's guess (word index), -1 = none
    uint32_t phaseId;
    PlayerMask seated;
    PlayerMask alive;
    PlayerMask acked;       // role phase
    PlayerMask candidates;  // vote
    int8_t vote[kMaxPlayers];  // -2 = not voted, -1 = nobody
    int8_t choices[kGuessChoices];
  };
  static_assert(std::is_trivially_copyable<State>::value, "save() copies State as bytes");

  static constexpr uint32_t kSaveVersion = 1;

  void enter(Phase phase);
  uint32_t phaseMs() const;
  void startClues();
  void startVote(uint8_t voteRound);
  void tally();
  void startGuess();
  void finish(Winner w);
  void advance();  // the current phase is over (timer or admin skip)

  const char* onAck(int pid);
  const char* onVote(int pid, int target);
  const char* onGuess(int pid, int word);

  bool isAlive(int pid) const { return hasPid(s_.alive, pid); }
  bool allAcked() const;
  bool allVoted() const;
  // Whether `viewer` (-1 or a non-seated pid = spectator/board) may see p's role.
  bool roleVisible(int viewer, int p) const;

  void writePlayers(int viewer, json::Writer& w) const;
  void writeSecret(int viewer, json::Writer& w) const;
  void writeClues(json::Writer& w) const;
  void writeVote(int viewer, json::Writer& w) const;
  void writeTally(json::Writer& w) const;
  void writeGuess(json::Writer& w) const;
  void writeWinner(json::Writer& w) const;

  State s_;
};
