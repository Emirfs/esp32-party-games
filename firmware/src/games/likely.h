#pragma once

// Who's Most Likely: rules in docs/design.md section 10, messages and views in
// docs/protocol.md. Each round the box picks a question ("Who is most likely
// to ...?"), everyone secretly votes for a player, the votes are revealed
// together and everyone who picked a most-voted player scores a point. The box
// only knows questions by index; the phones translate them (LIKELY_PROMPTS in
// web/src/i18n.ts).

#include <cstdint>
#include <type_traits>

#include "core/game.h"

class Likely : public Game {
 public:
  enum class Phase : uint8_t { Ask, Reveal, End };

  static constexpr GameInfo kInfo{"likely", 3, 15};

  // Question table size: must match LIKELY_PROMPTS in web/src/i18n.ts (every
  // language). At most 32 (the used-question set is a 32-bit mask).
  static constexpr int kPrompts = 30;
  static_assert(kPrompts <= 32, "used_ is a 32-bit mask");

  static constexpr uint32_t kRevealMs = 12000;

  explicit Likely(GameHost& host);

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
  int prompt() const { return s_.prompt; }
  uint32_t usedPrompts() const { return s_.used; }
  PlayerMask seated() const { return s_.seated; }
  PlayerMask top() const { return s_.top; }
  PlayerMask scored() const { return s_.scored; }
  int voteOf(int pid) const { return s_.vote[pid]; }
  int scoreOf(int pid) const { return s_.score[pid]; }

 private:
  struct Options {
    bool openVotes;
    uint8_t rounds;
    uint16_t voteSec;
  };

  struct State {
    Options opt;
    Phase phase;
    uint8_t round;   // 1-based
    uint8_t prompt;  // question index
    uint32_t used;   // questions asked so far (bit per index)
    uint32_t phaseId;
    PlayerMask seated;
    PlayerMask top;     // reveal: the most-voted player(s)
    PlayerMask scored;  // reveal: who scored this round
    int8_t vote[kMaxPlayers];    // -1 = not voted
    uint8_t score[kMaxPlayers];
  };
  static_assert(std::is_trivially_copyable<State>::value, "save() copies State as bytes");

  static constexpr uint32_t kSaveVersion = 1;

  void enter(Phase phase);
  uint32_t phaseMs() const;
  void startRound();
  void reveal();
  void advance();  // the current phase is over (timer or admin skip)
  bool allVoted() const;
  int topScore() const;

  void writeCommon(json::Writer& w) const;
  void writeReveal(json::Writer& w) const;

  State s_;
};
