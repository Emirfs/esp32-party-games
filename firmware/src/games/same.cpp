#include "same.h"

#include <cstring>
#include <memory>

#include "core/text.h"

namespace {

const char* phaseName(SameMind::Phase p) {
  switch (p) {
    case SameMind::Phase::Write: return "write";
    case SameMind::Phase::Reveal: return "reveal";
    case SameMind::Phase::End: break;
  }
  return "end";
}

int intOption(const json::Value& v, int lo, int hi, int fallback) {
  const int n = v.integer(fallback);
  return n >= lo && n <= hi ? n : fallback;
}

constexpr const char* kRoundBuzz = "[150]";

}  // namespace

SameMind::SameMind(GameHost& host) : Game(host) {
  memset(&s_, 0, sizeof s_);
  s_.phase = Phase::End;  // no game until setup()
}

const char* SameMind::setup(PlayerMask players, const json::Value& options) {
  if (players >> kMaxPlayers) return "bad_pid";
  const int n = countPids(players);
  if (n < kInfo.minPlayers) return "too_few";
  if (n > kInfo.maxPlayers) return "too_many";

  memset(&s_, 0, sizeof s_);
  s_.opt.rounds = static_cast<uint8_t>(intOption(options["rounds"], 3, 15, 8));
  s_.opt.writeSec = static_cast<uint16_t>(intOption(options["writeSec"], 15, 120, 30));
  s_.seated = players;
  s_.round = 1;
  startRound();
  return nullptr;
}

// ---------------------------------------------------------------- phases

uint32_t SameMind::phaseMs() const {
  switch (s_.phase) {
    case Phase::Write: return s_.opt.writeSec * 1000u;
    case Phase::Reveal: return kRevealMs;
    case Phase::End: break;
  }
  return 0;
}

void SameMind::enter(Phase phase) {
  s_.phase = phase;
  ++s_.phaseId;
  host_.setTimer(phaseMs());
  host_.phaseChanged();
}

void SameMind::startRound() {
  // A built-in question not asked yet in this game (rounds <= 15 < kPrompts).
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
  s_.used |= uint64_t{1} << s_.prompt;
  s_.question[0] = '\0';
  memset(s_.answer, 0, sizeof s_.answer);
  for (int p = 0; p < kMaxPlayers; ++p) s_.group[p] = -1;
  s_.scored = 0;
  enter(Phase::Write);
  host_.buzz(s_.seated, kRoundBuzz);
}

void SameMind::reveal() {
  // Group equal answers by their folded key; the biggest group(s) of two or
  // more score. Two key buffers only (keys are refolded): this runs on the
  // httpd task, whose stack is small.
  char key[sizeof s_.answer[0]], other[sizeof s_.answer[0]];
  int size[kMaxPlayers] = {};
  int groups = 0;
  for (int p = 0; p < kMaxPlayers; ++p) {
    s_.group[p] = -1;
    if (!hasPid(s_.seated, p) || s_.answer[p][0] == '\0') continue;
    text::fold(s_.answer[p], key, sizeof key);
    for (int q = 0; q < p && s_.group[p] < 0; ++q) {
      if (s_.group[q] < 0) continue;
      text::fold(s_.answer[q], other, sizeof other);
      if (strcmp(key, other) == 0) s_.group[p] = s_.group[q];
    }
    if (s_.group[p] < 0) s_.group[p] = static_cast<int8_t>(groups++);
    ++size[s_.group[p]];
  }
  int best = 0;
  for (int g = 0; g < groups; ++g)
    if (size[g] > best) best = size[g];
  s_.scored = 0;
  if (best >= 2) {
    for (int p = 0; p < kMaxPlayers; ++p) {
      if (s_.group[p] >= 0 && size[s_.group[p]] == best) {
        s_.scored |= static_cast<PlayerMask>(1u << p);
        ++s_.score[p];
      }
    }
  }
  enter(Phase::Reveal);
}

void SameMind::advance() {
  switch (s_.phase) {
    case Phase::Write: reveal(); break;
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

void SameMind::onTimer() { advance(); }

const char* SameMind::adminSkip() {
  if (s_.phase == Phase::End) return "not_allowed";
  advance();
  return nullptr;
}

// ---------------------------------------------------------------- actions

bool SameMind::allAnswered() const {
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.answer[p][0] == '\0' && host_.online(p)) return false;
  return true;
}

const char* SameMind::onAction(int pid, const json::Value& msg) {
  const char* t = msg["t"].str();
  const bool answer = strcmp(t, "answer") == 0;
  if (!answer && strcmp(t, "ack") != 0 && strcmp(t, "act") != 0 && strcmp(t, "vote") != 0) return "bad_msg";
  const int phaseId = msg["phaseId"].integer(-1);
  if (phaseId < 0) return "bad_msg";
  if (static_cast<uint32_t>(phaseId) != s_.phaseId) return "late";
  if (!hasPid(s_.seated, pid)) return "not_allowed";
  if (!answer) return "not_allowed";
  if (!msg["text"].isString()) return "bad_msg";
  if (s_.phase != Phase::Write) return "not_allowed";
  char cleaned[sizeof s_.answer[0]] = {};  // zeroed: the whole buffer goes into the state
  if (!text::clean(msg["text"].str(), cleaned, sizeof cleaned, kAnswerChars)) return "bad_text";
  memcpy(s_.answer[pid], cleaned, sizeof cleaned);
  if (allAnswered()) reveal();
  return nullptr;
}

// The admin replaces this round's question with their own: the answers so
// far are dropped and the round starts over (new phaseId, full timer).
const char* SameMind::onAdmin(const json::Value& msg) {
  if (strcmp(msg["t"].str(), "question") != 0) return "bad_msg";
  const int phaseId = msg["phaseId"].integer(-1);
  if (phaseId < 0 || !msg["text"].isString()) return "bad_msg";
  if (static_cast<uint32_t>(phaseId) != s_.phaseId) return "late";
  if (s_.phase != Phase::Write) return "not_allowed";
  char cleaned[sizeof s_.question] = {};  // zeroed: the whole buffer goes into the state
  if (!text::clean(msg["text"].str(), cleaned, sizeof cleaned, kQuestionChars)) return "bad_text";
  memcpy(s_.question, cleaned, sizeof cleaned);
  memset(s_.answer, 0, sizeof s_.answer);
  enter(Phase::Write);
  return nullptr;
}

int SameMind::topScore() const {
  int best = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.score[p] > best) best = s_.score[p];
  return best;
}

bool SameMind::won(int pid) const {
  if (s_.phase != Phase::End || !hasPid(s_.seated, pid)) return false;
  const int best = topScore();
  return best > 0 && s_.score[pid] == best;
}

// ---------------------------------------------------------------- views

// Scores are public: answers are revealed anyway. While answering, only my
// own answer is in my view; the board gets the count.
void SameMind::writeView(int viewer, json::Writer& w) const {
  const bool seated = hasPid(s_.seated, viewer);
  w.beginObject()
      .field("id", kInfo.id)
      .field("phase", phaseName(s_.phase))
      .field("phaseId", static_cast<long long>(s_.phaseId))
      .field("round", static_cast<int>(s_.round))
      .field("rounds", static_cast<int>(s_.opt.rounds))
      .field("prompt", static_cast<int>(s_.prompt));
  if (s_.question[0]) w.field("question", s_.question);
  w.field("seated", seated);
  if (seated)
    w.key("options")
        .beginObject()
        .field("rounds", static_cast<int>(s_.opt.rounds))
        .field("writeSec", static_cast<int>(s_.opt.writeSec))
        .endObject();
  w.key("players").beginArray();
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p)) w.beginObject().field("pid", p).field("score", static_cast<int>(s_.score[p])).endObject();
  w.endArray();

  switch (s_.phase) {
    case Phase::Write: {
      int done = 0;
      for (int p = 0; p < kMaxPlayers; ++p)
        if (hasPid(s_.seated, p) && s_.answer[p][0]) ++done;
      w.key("progress").beginObject().field("done", done).field("total", countPids(s_.seated)).endObject();
      if (seated) w.field("mine", s_.answer[viewer]);
      break;
    }
    case Phase::Reveal: {
      // One entry per group, biggest first, with everyone who wrote it.
      w.key("groups").beginArray();
      for (int size = kMaxPlayers; size >= 1; --size) {
        for (int g = 0; g < kMaxPlayers; ++g) {
          int members = 0, first = -1;
          for (int p = 0; p < kMaxPlayers; ++p)
            if (s_.group[p] == g) members++, first = first < 0 ? p : first;
          if (members != size) continue;
          w.beginObject().field("answer", s_.answer[first]).field("scored", hasPid(s_.scored, first));
          w.key("players").beginArray();
          for (int p = 0; p < kMaxPlayers; ++p)
            if (s_.group[p] == g) w.value(p);
          w.endArray().endObject();
        }
      }
      w.endArray();
      break;
    }
    case Phase::End: {
      const int best = topScore();
      w.key("winners").beginArray();
      for (int p = 0; p < kMaxPlayers; ++p)
        if (best > 0 && hasPid(s_.seated, p) && s_.score[p] == best) w.value(p);
      w.endArray();
      break;
    }
  }
  w.endObject();
}

void SameMind::privateView(int pid, json::Writer& w) const { writeView(pid, w); }

void SameMind::boardView(json::Writer& w) const { writeView(-1, w); }

// ---------------------------------------------------------------- snapshot

std::string SameMind::save() const {
  const uint32_t header[2] = {kSaveVersion, static_cast<uint32_t>(sizeof s_)};
  std::string blob(sizeof header + sizeof s_, '\0');
  memcpy(&blob[0], header, sizeof header);
  memcpy(&blob[sizeof header], &s_, sizeof s_);
  return blob;
}

bool SameMind::load(const uint8_t* data, size_t len) {
  uint32_t header[2];
  if (data == nullptr || len != sizeof header + sizeof(State)) return false;
  memcpy(header, data, sizeof header);
  if (header[0] != kSaveVersion || header[1] != sizeof(State)) return false;
  // On the heap: the state is about 2 KB and this may run on a small task stack.
  std::unique_ptr<State> copy(new State);
  State& s = *copy;
  memcpy(&s, data + sizeof header, sizeof s);
  if (s.phase > Phase::End || s.prompt >= kPrompts) return false;
  if (s.opt.rounds < 3 || s.opt.rounds > 15 || s.round < 1 || s.round > s.opt.rounds) return false;
  if (s.question[sizeof s.question - 1] != '\0') return false;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (s.answer[p][sizeof s.answer[p] - 1] != '\0' || s.group[p] < -1 || s.group[p] >= kMaxPlayers) return false;
  s_ = s;
  // The phase clock restarts: the state holds no absolute times.
  host_.setTimer(phaseMs());
  return true;
}
