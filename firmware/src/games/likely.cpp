#include "likely.h"

#include <cstring>

namespace {

const char* phaseName(Likely::Phase p) {
  switch (p) {
    case Likely::Phase::Ask: return "ask";
    case Likely::Phase::Reveal: return "reveal";
    case Likely::Phase::End: break;
  }
  return "end";
}

bool boolOption(const json::Value& v, bool fallback) { return v.isBool() ? v.boolean() : fallback; }

int intOption(const json::Value& v, int lo, int hi, int fallback) {
  const int n = v.integer(fallback);
  return n >= lo && n <= hi ? n : fallback;
}

constexpr int8_t kNoVote = -1;
// Same pattern on every phone when a new question appears.
constexpr const char* kAskBuzz = "[150]";

}  // namespace

Likely::Likely(GameHost& host) : Game(host) {
  memset(&s_, 0, sizeof s_);
  s_.phase = Phase::End;  // no game until setup()
}

const char* Likely::setup(PlayerMask players, const json::Value& options) {
  if (players >> kMaxPlayers) return "bad_pid";
  const int n = countPids(players);
  if (n < kInfo.minPlayers) return "too_few";
  if (n > kInfo.maxPlayers) return "too_many";

  memset(&s_, 0, sizeof s_);
  s_.opt.openVotes = boolOption(options["openVotes"], false);
  s_.opt.rounds = static_cast<uint8_t>(intOption(options["rounds"], 3, 20, 10));
  s_.opt.voteSec = static_cast<uint16_t>(intOption(options["voteSec"], 10, 120, 30));
  s_.seated = players;
  s_.round = 1;
  startRound();
  return nullptr;
}

// ---------------------------------------------------------------- phases

uint32_t Likely::phaseMs() const {
  switch (s_.phase) {
    case Phase::Ask: return s_.opt.voteSec * 1000u;
    case Phase::Reveal: return kRevealMs;
    case Phase::End: break;
  }
  return 0;
}

void Likely::enter(Phase phase) {
  s_.phase = phase;
  ++s_.phaseId;
  host_.setTimer(phaseMs());
  host_.phaseChanged();
}

void Likely::startRound() {
  // A question not asked yet in this game (rounds <= 20 < kPrompts).
  int unused = 0;
  for (int i = 0; i < kPrompts; ++i)
    if (!(s_.used >> i & 1)) ++unused;
  if (unused == 0) s_.used = 0, unused = kPrompts;
  int nth = static_cast<int>(host_.rng().below(static_cast<uint32_t>(unused)));
  for (int i = 0; i < kPrompts; ++i) {
    if (s_.used >> i & 1) continue;
    if (nth-- == 0) {
      s_.prompt = static_cast<uint8_t>(i);
      break;
    }
  }
  s_.used |= 1u << s_.prompt;
  for (int p = 0; p < kMaxPlayers; ++p) s_.vote[p] = kNoVote;
  s_.top = 0;
  s_.scored = 0;
  enter(Phase::Ask);
  host_.buzz(s_.seated, kAskBuzz);
}

void Likely::reveal() {
  int votes[kMaxPlayers] = {};
  int best = 0;
  for (int p = 0; p < kMaxPlayers; ++p) {
    if (hasPid(s_.seated, p) && s_.vote[p] >= 0) {
      const int n = ++votes[s_.vote[p]];
      if (n > best) best = n;
    }
  }
  s_.top = 0;
  s_.scored = 0;
  if (best > 0) {
    for (int p = 0; p < kMaxPlayers; ++p)
      if (votes[p] == best) s_.top |= static_cast<PlayerMask>(1u << p);
    for (int p = 0; p < kMaxPlayers; ++p) {
      if (hasPid(s_.seated, p) && hasPid(s_.top, s_.vote[p])) {
        s_.scored |= static_cast<PlayerMask>(1u << p);
        ++s_.score[p];
      }
    }
  }
  enter(Phase::Reveal);
}

void Likely::advance() {
  switch (s_.phase) {
    case Phase::Ask: reveal(); break;
    case Phase::Reveal:
      if (s_.round >= s_.opt.rounds) {
        enter(Phase::End);
      } else {
        ++s_.round;
        startRound();
      }
      break;
    case Phase::End: break;
  }
}

void Likely::onTimer() { advance(); }

const char* Likely::adminSkip() {
  if (s_.phase == Phase::End) return "not_allowed";
  advance();
  return nullptr;
}

// ---------------------------------------------------------------- actions

bool Likely::allVoted() const {
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.vote[p] == kNoVote && host_.online(p)) return false;
  return true;
}

const char* Likely::onAction(int pid, const json::Value& msg) {
  const char* t = msg["t"].str();
  const bool vote = strcmp(t, "vote") == 0;
  if (!vote && strcmp(t, "ack") != 0 && strcmp(t, "act") != 0) return "bad_msg";
  const int phaseId = msg["phaseId"].integer(-1);
  if (phaseId < 0) return "bad_msg";
  if (static_cast<uint32_t>(phaseId) != s_.phaseId) return "late";
  if (!hasPid(s_.seated, pid)) return "not_allowed";
  if (!vote) return "not_allowed";  // this game has no role card and no night

  const json::Value target = msg["target"];
  if (!target.isNumber()) return "bad_msg";
  const int to = target.integer(-99);
  if (s_.phase != Phase::Ask) return "not_allowed";
  if (!hasPid(s_.seated, to)) return "bad_target";
  s_.vote[pid] = static_cast<int8_t>(to);
  if (allVoted()) reveal();
  return nullptr;
}

int Likely::topScore() const {
  int best = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.score[p] > best) best = s_.score[p];
  return best;
}

bool Likely::won(int pid) const {
  if (s_.phase != Phase::End || !hasPid(s_.seated, pid)) return false;
  const int best = topScore();
  return best > 0 && s_.score[pid] == best;
}

// ---------------------------------------------------------------- views

// Scores and who scored are public only with open votes or at the end: with
// anonymous votes, a public "+1" would tell the table who voted for whom.
void Likely::writeCommon(json::Writer& w) const {
  w.field("id", kInfo.id)
      .field("phase", phaseName(s_.phase))
      .field("phaseId", static_cast<long long>(s_.phaseId))
      .field("round", static_cast<int>(s_.round))
      .field("rounds", static_cast<int>(s_.opt.rounds))
      .field("prompt", static_cast<int>(s_.prompt))
      .field("openVotes", s_.opt.openVotes);
}

void Likely::writeReveal(json::Writer& w) const {
  w.key("reveal").beginObject();
  w.key("counts").beginArray();
  for (int target = 0; target < kMaxPlayers; ++target) {
    int n = 0;
    for (int p = 0; p < kMaxPlayers; ++p)
      if (hasPid(s_.seated, p) && s_.vote[p] == target) ++n;
    if (n > 0) w.beginObject().field("pid", target).field("n", n).endObject();
  }
  w.endArray();
  w.key("top").beginArray();
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.top, p)) w.value(p);
  w.endArray();
  if (s_.opt.openVotes) {
    w.key("votes").beginArray();
    for (int p = 0; p < kMaxPlayers; ++p)
      if (hasPid(s_.seated, p) && s_.vote[p] >= 0)
        w.beginObject().field("voter", p).field("target", static_cast<int>(s_.vote[p])).endObject();
    w.endArray();
    w.key("scored").beginArray();
    for (int p = 0; p < kMaxPlayers; ++p)
      if (hasPid(s_.scored, p)) w.value(p);
    w.endArray();
  }
  w.endObject();
}

void Likely::privateView(int pid, json::Writer& w) const {
  const bool seated = hasPid(s_.seated, pid);
  const bool scoresPublic = s_.opt.openVotes || s_.phase == Phase::End;
  w.beginObject();
  writeCommon(w);
  w.field("seated", seated);
  if (seated) {
    w.key("options")
        .beginObject()
        .field("openVotes", s_.opt.openVotes)
        .field("rounds", static_cast<int>(s_.opt.rounds))
        .field("voteSec", static_cast<int>(s_.opt.voteSec))
        .endObject();
  }
  w.key("players").beginArray();
  for (int p = 0; p < kMaxPlayers; ++p) {
    if (!hasPid(s_.seated, p)) continue;
    w.beginObject().field("pid", p);
    if (scoresPublic || (seated && p == pid)) w.field("score", static_cast<int>(s_.score[p]));
    w.endObject();
  }
  w.endArray();

  int cast = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.vote[p] != kNoVote) ++cast;
  switch (s_.phase) {
    case Phase::Ask:
      w.key("vote").beginObject();
      if (seated) w.field("mine", static_cast<int>(s_.vote[pid]));
      w.field("cast", cast).field("voters", countPids(s_.seated)).endObject();
      break;
    case Phase::Reveal:
      writeReveal(w);
      if (seated) w.field("mine", static_cast<int>(s_.vote[pid])).field("scoredMe", hasPid(s_.scored, pid));
      break;
    case Phase::End: break;
  }
  if (s_.phase == Phase::End) {
    const int best = topScore();
    w.key("winners").beginArray();
    for (int p = 0; p < kMaxPlayers; ++p)
      if (best > 0 && hasPid(s_.seated, p) && s_.score[p] == best) w.value(p);
    w.endArray();
  }
  w.endObject();
}

void Likely::boardView(json::Writer& w) const {
  // The board is exactly a spectator's view: everything in it is public.
  privateView(-1, w);
}

// ---------------------------------------------------------------- snapshot

std::string Likely::save() const {
  const uint32_t header[2] = {kSaveVersion, static_cast<uint32_t>(sizeof s_)};
  std::string blob(sizeof header + sizeof s_, '\0');
  memcpy(&blob[0], header, sizeof header);
  memcpy(&blob[sizeof header], &s_, sizeof s_);
  return blob;
}

bool Likely::load(const uint8_t* data, size_t len) {
  uint32_t header[2];
  if (data == nullptr || len != sizeof header + sizeof(State)) return false;
  memcpy(header, data, sizeof header);
  if (header[0] != kSaveVersion || header[1] != sizeof(State)) return false;
  State s;
  memcpy(&s, data + sizeof header, sizeof s);
  if (s.phase > Phase::End || s.prompt >= kPrompts) return false;
  if (s.opt.rounds < 3 || s.opt.rounds > 20 || s.round < 1 || s.round > s.opt.rounds) return false;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (s.vote[p] < kNoVote || s.vote[p] >= kMaxPlayers) return false;
  s_ = s;
  // The phase clock restarts: the state holds no absolute times.
  host_.setTimer(phaseMs());
  return true;
}
