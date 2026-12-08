#include "spy.h"

#include <cstring>

namespace {

const char* roleName(Spy::Role r, bool impostor) {
  if (r != Spy::Role::Spy) return "civilian";
  return impostor ? "impostor" : "spy";
}

const char* phaseName(Spy::Phase p) {
  switch (p) {
    case Spy::Phase::Role: return "role";
    case Spy::Phase::Clues: return "clues";
    case Spy::Phase::Vote: return "vote";
    case Spy::Phase::Verdict: return "verdict";
    case Spy::Phase::Guess: return "guess";
    case Spy::Phase::End: break;
  }
  return "end";
}

bool boolOption(const json::Value& v, bool fallback) { return v.isBool() ? v.boolean() : fallback; }

int intOption(const json::Value& v, int lo, int hi, int fallback) {
  const int n = v.integer(fallback);
  return n >= lo && n <= hi ? n : fallback;
}

constexpr int8_t kNoVote = -2;
constexpr int8_t kNobody = -1;
// Same pattern on every phone at the start of each clue round.
constexpr const char* kClueBuzz = "[300]";

}  // namespace

Spy::Spy(GameHost& host, Variant variant) : Game(host), variant_(variant) {
  memset(&s_, 0, sizeof s_);
  s_.phase = Phase::End;  // no game until setup()
}

const char* Spy::setup(PlayerMask players, const json::Value& options) {
  if (players >> kMaxPlayers) return "bad_pid";
  const int n = countPids(players);
  if (n < kInfo.minPlayers) return "too_few";
  if (n > kInfo.maxPlayers) return "too_many";

  memset(&s_, 0, sizeof s_);
  s_.opt.spyKnowsCategory = boolOption(options["spyKnowsCategory"], true);
  s_.opt.lastGuess = boolOption(options["lastGuess"], true);
  s_.opt.rounds = static_cast<uint8_t>(intOption(options["rounds"], 1, 5, 3));
  s_.opt.clueSec = static_cast<uint16_t>(intOption(options["clueSec"], 30, 600, 180));
  s_.opt.voteSec = static_cast<uint16_t>(intOption(options["voteSec"], 20, 180, 60));

  int seatedPids[kMaxPlayers];
  int count = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(players, p)) seatedPids[count++] = p;
  Rng& rng = host_.rng();
  s_.spy = static_cast<int8_t>(seatedPids[rng.below(static_cast<uint32_t>(count))]);
  if (impostor()) {
    // Nobody knows their role, so there is no category hint and no guess.
    s_.opt.spyKnowsCategory = false;
    s_.opt.lastGuess = false;
    s_.category = static_cast<uint8_t>(rng.below(kPairs));
    s_.word = static_cast<uint8_t>(rng.below(2));
  } else {
    s_.category = static_cast<uint8_t>(rng.below(kCategories));
    s_.word = static_cast<uint8_t>(rng.below(kWordsPerCategory));
  }

  for (int p = 0; p < kMaxPlayers; ++p) s_.vote[p] = kNoVote;
  for (int i = 0; i < kGuessChoices; ++i) s_.choices[i] = kNobody;
  s_.seated = s_.alive = players;
  s_.winner = Winner::None;
  s_.round = 1;
  s_.voteRound = 1;
  s_.first = kNobody;
  s_.outNow = kNobody;
  s_.guess = kNobody;
  enter(Phase::Role);
  return nullptr;
}

// ---------------------------------------------------------------- phases

uint32_t Spy::phaseMs() const {
  switch (s_.phase) {
    case Phase::Role: return kRoleMs;
    case Phase::Clues: return s_.opt.clueSec * 1000u;
    case Phase::Vote: return s_.opt.voteSec * 1000u;
    case Phase::Verdict: return kVerdictMs;
    case Phase::Guess: return kGuessMs;
    case Phase::End: break;
  }
  return 0;
}

void Spy::enter(Phase phase) {
  s_.phase = phase;
  ++s_.phaseId;
  host_.setTimer(phaseMs());
  host_.phaseChanged();
}

void Spy::startClues() {
  int alive[kMaxPlayers];
  int n = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (isAlive(p)) alive[n++] = p;
  // Uniform over everyone alive, the spy included: any other rule would tell
  // the table something about the first speaker.
  s_.first = static_cast<int8_t>(alive[host_.rng().below(static_cast<uint32_t>(n))]);
  enter(Phase::Clues);
  host_.buzz(s_.seated, kClueBuzz);
}

void Spy::startVote(uint8_t voteRound) {
  s_.voteRound = voteRound;
  if (voteRound == 1) s_.candidates = s_.alive;
  for (int p = 0; p < kMaxPlayers; ++p) s_.vote[p] = kNoVote;
  s_.runoff = false;
  s_.outNow = kNobody;
  enter(Phase::Vote);
}

void Spy::tally() {
  int votes[kMaxPlayers] = {};
  int nobody = 0;
  for (int p = 0; p < kMaxPlayers; ++p) {
    if (!hasPid(s_.seated, p)) continue;
    if (s_.vote[p] == kNobody) ++nobody;
    else if (s_.vote[p] >= 0) ++votes[s_.vote[p]];
  }
  int best = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (votes[p] > best) best = votes[p];

  s_.outNow = kNobody;
  s_.runoff = false;
  if (best > 0 && nobody < best) {
    PlayerMask tied = 0;
    for (int p = 0; p < kMaxPlayers; ++p)
      if (votes[p] == best) tied |= static_cast<PlayerMask>(1u << p);
    if (countPids(tied) == 1) {
      for (int p = 0; p < kMaxPlayers; ++p)
        if (hasPid(tied, p)) s_.outNow = static_cast<int8_t>(p);
      s_.alive &= static_cast<PlayerMask>(~tied);
    } else if (s_.voteRound == 1) {
      s_.runoff = true;
      s_.candidates = tied;
    }
    // Still tied in round 2: nobody is out.
  }
  enter(Phase::Verdict);
}

void Spy::startGuess() {
  // The secret word plus kGuessChoices - 1 other words of its category, shuffled.
  int8_t words[kWordsPerCategory];
  int n = 0;
  for (int i = 0; i < kWordsPerCategory; ++i)
    if (i != s_.word) words[n++] = static_cast<int8_t>(i);
  Rng& rng = host_.rng();
  rng.shuffle(words, static_cast<size_t>(n));
  s_.choices[0] = static_cast<int8_t>(s_.word);
  for (int i = 1; i < kGuessChoices; ++i) s_.choices[i] = words[i - 1];
  rng.shuffle(s_.choices, kGuessChoices);
  s_.guess = kNobody;
  enter(Phase::Guess);
}

void Spy::finish(Winner w) {
  s_.winner = w;
  enter(Phase::End);
}

void Spy::advance() {
  switch (s_.phase) {
    case Phase::Role: startClues(); break;
    case Phase::Clues: startVote(1); break;
    case Phase::Vote: tally(); break;
    case Phase::Verdict:
      if (s_.runoff) {
        startVote(2);
      } else if (s_.outNow == s_.spy) {
        if (s_.opt.lastGuess) startGuess();
        else finish(Winner::Civilians);
      } else if (s_.round >= s_.opt.rounds || countPids(s_.alive) <= 2) {
        finish(Winner::Spy);
      } else {
        ++s_.round;
        startClues();
      }
      break;
    case Phase::Guess: finish(Winner::Civilians); break;  // time ran out without a guess
    case Phase::End: break;
  }
}

void Spy::onTimer() { advance(); }

const char* Spy::adminSkip() {
  // The guess belongs to the spy alone; skipping it would decide the game.
  if (s_.phase == Phase::Guess || s_.phase == Phase::End) return "not_allowed";
  advance();
  return nullptr;
}

// ---------------------------------------------------------------- actions

bool Spy::allAcked() const {
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && !hasPid(s_.acked, p) && host_.online(p)) return false;
  return true;
}

bool Spy::allVoted() const {
  for (int p = 0; p < kMaxPlayers; ++p)
    if (isAlive(p) && s_.vote[p] == kNoVote && host_.online(p)) return false;
  return true;
}

const char* Spy::onAction(int pid, const json::Value& msg) {
  const char* t = msg["t"].str();
  const bool ack = strcmp(t, "ack") == 0;
  const bool act = strcmp(t, "act") == 0;
  const bool vote = strcmp(t, "vote") == 0;
  if (!ack && !act && !vote) return "bad_msg";
  const int phaseId = msg["phaseId"].integer(-1);
  if (phaseId < 0) return "bad_msg";
  if (static_cast<uint32_t>(phaseId) != s_.phaseId) return "late";
  if (!hasPid(s_.seated, pid)) return "not_allowed";
  if (ack) return onAck(pid);

  const json::Value target = msg["target"];
  if (!target.isNumber()) return "bad_msg";
  const int to = target.integer(-99);
  return act ? onGuess(pid, to) : onVote(pid, to);
}

const char* Spy::onAck(int pid) {
  if (s_.phase != Phase::Role) return "not_allowed";
  s_.acked |= static_cast<PlayerMask>(1u << pid);
  if (allAcked()) startClues();
  return nullptr;
}

const char* Spy::onVote(int pid, int target) {
  if (s_.phase != Phase::Vote || !isAlive(pid)) return "not_allowed";
  if (target != kNobody && !hasPid(s_.candidates, target)) return "bad_target";
  s_.vote[pid] = static_cast<int8_t>(target);
  if (allVoted()) tally();
  return nullptr;
}

const char* Spy::onGuess(int pid, int word) {
  if (s_.phase != Phase::Guess || pid != s_.spy) return "not_allowed";
  bool offered = false;
  for (int i = 0; i < kGuessChoices; ++i) offered = offered || s_.choices[i] == word;
  if (!offered) return "bad_target";
  s_.guess = static_cast<int8_t>(word);
  finish(word == s_.word ? Winner::Spy : Winner::Civilians);
  return nullptr;
}

bool Spy::won(int pid) const {
  if (s_.phase != Phase::End || !hasPid(s_.seated, pid) || s_.winner == Winner::None) return false;
  return (pid == s_.spy) == (s_.winner == Winner::Spy);
}

// ---------------------------------------------------------------- views

bool Spy::roleVisible(int viewer, int p) const {
  if (s_.phase == Phase::End) return true;
  if (!isAlive(p)) return true;  // voted out: always revealed
  // The impostor does not know they are the impostor, so nobody sees their own role.
  return hasPid(s_.seated, viewer) && viewer == p && !impostor();
}

void Spy::writePlayers(int viewer, json::Writer& w) const {
  w.key("players").beginArray();
  for (int p = 0; p < kMaxPlayers; ++p) {
    if (!hasPid(s_.seated, p)) continue;
    w.beginObject().field("pid", p).field("alive", isAlive(p));
    if (roleVisible(viewer, p)) w.field("role", roleName(p == s_.spy ? Role::Spy : Role::Civilian, impostor()));
    w.endObject();
  }
  w.endArray();
}

void Spy::writeSecret(int viewer, json::Writer& w) const {
  const bool end = s_.phase == Phase::End;
  if (!end && !hasPid(s_.seated, viewer)) return;
  if (impostor()) {
    // Everyone sees their own word only; at the end, the civilians' side.
    w.key("secret").beginObject().field("pair", static_cast<int>(s_.category));
    w.field("side", end ? static_cast<int>(s_.word) : sideOf(viewer)).endObject();
    return;
  }
  const bool spy = !end && viewer == s_.spy;
  w.key("secret").beginObject();
  if (!spy || s_.opt.spyKnowsCategory) w.field("category", static_cast<int>(s_.category));
  if (!spy) w.field("word", static_cast<int>(s_.word));
  w.endObject();
}

void Spy::writeClues(json::Writer& w) const {
  w.key("clues").beginObject().field("first", static_cast<int>(s_.first));
  w.key("order").beginArray();
  for (int i = 0; i < kMaxPlayers; ++i) {
    const int p = (s_.first + i) % kMaxPlayers;
    if (isAlive(p)) w.value(p);
  }
  w.endArray().endObject();
}

void Spy::writeVote(int viewer, json::Writer& w) const {
  w.key("vote").beginObject().field("round", static_cast<int>(s_.voteRound));
  w.key("candidates").beginArray();
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.candidates, p)) w.value(p);
  w.endArray();
  if (viewer >= 0) w.field("mine", static_cast<int>(s_.vote[viewer]));
  int cast = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (isAlive(p) && s_.vote[p] != kNoVote) ++cast;
  w.field("cast", cast).field("voters", countPids(s_.alive)).endObject();
}

void Spy::writeTally(json::Writer& w) const {
  w.key("tally").beginObject().field("round", static_cast<int>(s_.voteRound));
  w.key("votes").beginArray();
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.vote[p] != kNoVote)
      w.beginObject().field("voter", p).field("target", static_cast<int>(s_.vote[p])).endObject();
  w.endArray();
  w.field("out", static_cast<int>(s_.outNow));
  if (s_.outNow >= 0) w.field("role", roleName(s_.outNow == s_.spy ? Role::Spy : Role::Civilian, impostor()));
  w.field("runoff", s_.runoff).endObject();
}

void Spy::writeGuess(json::Writer& w) const {
  if (s_.choices[0] < 0) return;  // the spy never got to guess
  w.key("guess").beginObject().field("spy", static_cast<int>(s_.spy));
  w.key("choices").beginArray();
  for (int i = 0; i < kGuessChoices; ++i) w.value(static_cast<int>(s_.choices[i]));
  w.endArray();
  w.field("category", static_cast<int>(s_.category)).field("pick", static_cast<int>(s_.guess)).endObject();
}

void Spy::writeWinner(json::Writer& w) const {
  if (s_.phase == Phase::End)
    w.field("winner", s_.winner != Winner::Spy ? "civilians" : impostor() ? "impostor" : "spy");
}

void Spy::privateView(int pid, json::Writer& w) const {
  const bool seated = hasPid(s_.seated, pid);
  w.beginObject()
      .field("id", info().id)
      .field("phase", phaseName(s_.phase))
      .field("phaseId", static_cast<long long>(s_.phaseId))
      .field("round", static_cast<int>(s_.round))
      .field("rounds", static_cast<int>(s_.opt.rounds))
      .field("seated", seated);
  if (!seated) {
    writePlayers(-1, w);
    writeSecret(-1, w);
    writeWinner(w);
    w.endObject();
    return;
  }

  w.key("options").beginObject();
  if (!impostor()) w.field("spyKnowsCategory", s_.opt.spyKnowsCategory).field("lastGuess", s_.opt.lastGuess);
  w.field("rounds", static_cast<int>(s_.opt.rounds))
      .field("clueSec", static_cast<int>(s_.opt.clueSec))
      .field("voteSec", static_cast<int>(s_.opt.voteSec))
      .endObject();
  writePlayers(pid, w);
  if (roleVisible(pid, pid) || !impostor())
    w.field("role", roleName(pid == s_.spy ? Role::Spy : Role::Civilian, impostor()));
  w.field("alive", isAlive(pid));
  writeSecret(pid, w);

  switch (s_.phase) {
    case Phase::Role:
      w.field("acked", hasPid(s_.acked, pid))
          .field("ackCount", countPids(s_.acked))
          .field("ackTotal", countPids(s_.seated));
      break;
    case Phase::Clues: writeClues(w); break;
    case Phase::Vote: writeVote(pid, w); break;
    case Phase::Verdict: writeTally(w); break;
    case Phase::Guess:
    case Phase::End: writeGuess(w); break;
  }
  writeWinner(w);
  w.endObject();
}

void Spy::boardView(json::Writer& w) const {
  w.beginObject()
      .field("id", info().id)
      .field("phase", phaseName(s_.phase))
      .field("phaseId", static_cast<long long>(s_.phaseId))
      .field("round", static_cast<int>(s_.round))
      .field("rounds", static_cast<int>(s_.opt.rounds));
  writePlayers(-1, w);
  switch (s_.phase) {
    case Phase::Role:
      w.field("acted", countPids(s_.acked)).field("actors", countPids(s_.seated));
      break;
    case Phase::Clues: writeClues(w); break;
    case Phase::Vote: writeVote(-1, w); break;
    case Phase::Verdict: writeTally(w); break;
    case Phase::Guess: writeGuess(w); break;
    case Phase::End:
      writeSecret(-1, w);
      writeGuess(w);
      break;
  }
  writeWinner(w);
  w.endObject();
}

// ---------------------------------------------------------------- snapshot

std::string Spy::save() const {
  const uint32_t header[2] = {kSaveVersion, static_cast<uint32_t>(sizeof s_)};
  std::string blob(sizeof header + sizeof s_, '\0');
  memcpy(&blob[0], header, sizeof header);
  memcpy(&blob[sizeof header], &s_, sizeof s_);
  return blob;
}

bool Spy::load(const uint8_t* data, size_t len) {
  uint32_t header[2];
  if (data == nullptr || len != sizeof header + sizeof(State)) return false;
  memcpy(header, data, sizeof header);
  if (header[0] != kSaveVersion || header[1] != sizeof(State)) return false;
  State s;
  memcpy(&s, data + sizeof header, sizeof s);
  if (s.phase > Phase::End || s.winner > Winner::Spy) return false;
  if (impostor() ? (s.category >= kPairs || s.word > 1 || s.opt.lastGuess)
                 : (s.category >= kCategories || s.word >= kWordsPerCategory))
    return false;
  if (s.opt.rounds < 1 || s.opt.rounds > 5 || s.voteRound < 1 || s.voteRound > 2) return false;
  if (s.spy < 0 || s.spy >= kMaxPlayers || !hasPid(s.seated, s.spy)) return false;
  if (s.first < kNobody || s.first >= kMaxPlayers || s.outNow < kNobody || s.outNow >= kMaxPlayers ||
      s.guess < kNobody || s.guess >= kWordsPerCategory)
    return false;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (s.vote[p] < kNoVote || s.vote[p] >= kMaxPlayers) return false;
  for (int i = 0; i < kGuessChoices; ++i)
    if (s.choices[i] < kNobody || s.choices[i] >= kWordsPerCategory) return false;
  s_ = s;
  // The phase clock restarts: the state holds no absolute times.
  host_.setTimer(phaseMs());
  return true;
}
