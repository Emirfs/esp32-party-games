#pragma once

// Who's the Spy and its variant Impostor Word: rules in docs/design.md
// sections 9 and 11, messages and views in docs/protocol.md.
//
// Spy: everyone but the spy gets the same secret word; the spy sees only the
// category. Impostor: everyone gets a word from a pair of similar words; the
// impostor gets the other one and, unlike the spy, does not know it. The two
// share clues, votes, rounds and the win check; the impostor has no guess.
//
// The box only knows words by index, the phones translate them (SPY_WORDS and
// IMPOSTOR_PAIRS in web/src/i18n.ts). All state is indexed by pid and kept in
// one trivially copyable struct, like Vampires.

#include <cstdint>
#include <type_traits>

#include "core/game.h"

class Spy : public Game {
 public:
  enum class Role : uint8_t { Civilian, Spy };
  enum class Phase : uint8_t { Role, Clues, Vote, Verdict, Guess, End };
  enum class Winner : uint8_t { None, Civilians, Spy };  // Spy = the spy or the impostor
  enum class Variant : uint8_t { Spy, Impostor };

  static constexpr GameInfo kInfo{"spy", 4, 15};
  static constexpr GameInfo kImpostorInfo{"impostor", 4, 15};

  // Impostor word pairs: must match IMPOSTOR_PAIRS in web/src/i18n.ts.
  static constexpr int kPairs = 40;

  // Word table shape: must match SPY_WORDS in web/src/i18n.ts (every language).
  static constexpr int kCategories = 10;
  static constexpr int kWordsPerCategory = 12;
  // Words the caught spy chooses from (the secret word among them).
  static constexpr int kGuessChoices = 8;

  // Phase timers (ms). Clues and vote come from the options.
  static constexpr uint32_t kRoleMs = 90000;
  static constexpr uint32_t kVerdictMs = 8000;
  static constexpr uint32_t kGuessMs = 30000;

  explicit Spy(GameHost& host, Variant variant = Variant::Spy);

  const GameInfo& info() const override { return variant_ == Variant::Impostor ? kImpostorInfo : kInfo; }
  Variant variant() const { return variant_; }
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
    uint8_t category;  // Impostor: the word pair
    uint8_t word;      // Impostor: the civilians' side of the pair (0/1)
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

  bool impostor() const { return variant_ == Variant::Impostor; }
  // The pair side (0/1) a player's word is on (Impostor only).
  int sideOf(int pid) const { return pid == s_.spy ? 1 - s_.word : s_.word; }

  const Variant variant_;
  State s_;
};
