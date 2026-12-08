#include "wrote.h"

#include <cstring>
#include <memory>

#include "core/text.h"

namespace {

const char* phaseName(WhoWrote::Phase p) {
  switch (p) {
    case WhoWrote::Phase::Write: return "write";
    case WhoWrote::Phase::Guess: return "guess";
    case WhoWrote::Phase::Reveal: return "reveal";
    case WhoWrote::Phase::End: break;
  }
  return "end";
}

int intOption(const json::Value& v, int lo, int hi, int fallback) {
  const int n = v.integer(fallback);
  return n >= lo && n <= hi ? n : fallback;
}

constexpr int8_t kNone = -1;
constexpr const char* kRoundBuzz = "[150]";

}  // namespace

WhoWrote::WhoWrote(GameHost& host) : Game(host) {
  memset(&s_, 0, sizeof s_);
  s_.phase = Phase::End;  // no game until setup()
}

const char* WhoWrote::setup(PlayerMask players, const json::Value& options) {
  if (players >> kMaxPlayers) return "bad_pid";
  const int n = countPids(players);
  if (n < kInfo.minPlayers) return "too_few";
  if (n > kInfo.maxPlayers) return "too_many";

  memset(&s_, 0, sizeof s_);
  s_.opt.rounds = static_cast<uint8_t>(intOption(options["rounds"], 3, 10, 5));
  s_.opt.writeSec = static_cast<uint16_t>(intOption(options["writeSec"], 20, 180, 60));
  s_.opt.guessSec = static_cast<uint16_t>(intOption(options["guessSec"], 20, 180, 60));
  s_.seated = players;
  s_.round = 1;
  startRound();
  return nullptr;
}

// ---------------------------------------------------------------- phases

uint32_t WhoWrote::phaseMs() const {
  switch (s_.phase) {
    case Phase::Write: return s_.opt.writeSec * 1000u;
    case Phase::Guess: return s_.opt.guessSec * 1000u;
    case Phase::Reveal: return kRevealMs;
    case Phase::End: break;
  }
  return 0;
}

void WhoWrote::enter(Phase phase) {
  s_.phase = phase;
  ++s_.phaseId;
  host_.setTimer(phaseMs());
  host_.phaseChanged();
}

void WhoWrote::startRound() {
  // A built-in question not asked yet in this game (rounds <= 10 < kPrompts).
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
  s_.question[0] = '\0';
  memset(s_.answer, 0, sizeof s_.answer);
  memset(s_.guess, kNone, sizeof s_.guess);
  memset(s_.order, kNone, sizeof s_.order);
  memset(s_.correct, 0, sizeof s_.correct);
  s_.count = 0;
  enter(Phase::Write);
  host_.buzz(s_.seated, kRoundBuzz);
}

void WhoWrote::endWrite() {
  // Shuffled so the order says nothing about who wrote what.
  int8_t authors[kMaxPlayers];
  int n = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.answer[p][0]) authors[n++] = static_cast<int8_t>(p);
  host_.rng().shuffle(authors, static_cast<size_t>(n));
  memset(s_.order, kNone, sizeof s_.order);
  memcpy(s_.order, authors, static_cast<size_t>(n));
  s_.count = static_cast<uint8_t>(n);
  memset(s_.guess, kNone, sizeof s_.guess);
  // With fewer than two answers there is nothing to guess.
  if (n < 2) reveal();
  else enter(Phase::Guess);
}

void WhoWrote::reveal() {
  for (int p = 0; p < kMaxPlayers; ++p) {
    s_.correct[p] = 0;
    if (!hasPid(s_.seated, p)) continue;
    for (int k = 0; k < s_.count; ++k)
      if (s_.guess[p][k] >= 0 && s_.guess[p][k] == s_.order[k]) ++s_.correct[p];
    s_.score[p] = static_cast<uint8_t>(s_.score[p] + s_.correct[p]);
  }
  enter(Phase::Reveal);
}

void WhoWrote::advance() {
  switch (s_.phase) {
    case Phase::Write: endWrite(); break;
    case Phase::Guess: reveal(); break;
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

void WhoWrote::onTimer() { advance(); }

const char* WhoWrote::adminSkip() {
  if (s_.phase == Phase::End) return "not_allowed";
  advance();
  return nullptr;
}

// ---------------------------------------------------------------- actions

bool WhoWrote::allAnswered() const {
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.answer[p][0] == '\0' && host_.online(p)) return false;
  return true;
}

bool WhoWrote::allGuessed() const {
  for (int p = 0; p < kMaxPlayers; ++p) {
    if (!hasPid(s_.seated, p) || !host_.online(p)) continue;
    for (int k = 0; k < s_.count; ++k)
      if (s_.order[k] != p && s_.guess[p][k] < 0) return false;
  }
  return true;
}

const char* WhoWrote::onAction(int pid, const json::Value& msg) {
  const char* t = msg["t"].str();
  const bool answer = strcmp(t, "answer") == 0;
  const bool act = strcmp(t, "act") == 0;
  if (!answer && !act && strcmp(t, "ack") != 0 && strcmp(t, "vote") != 0) return "bad_msg";
  const int phaseId = msg["phaseId"].integer(-1);
  if (phaseId < 0) return "bad_msg";
  if (static_cast<uint32_t>(phaseId) != s_.phaseId) return "late";
  if (!hasPid(s_.seated, pid)) return "not_allowed";

  if (answer) {
    if (!msg["text"].isString()) return "bad_msg";
    if (s_.phase != Phase::Write) return "not_allowed";
    char cleaned[sizeof s_.answer[0]] = {};  // zeroed: the whole buffer goes into the state
    if (!text::clean(msg["text"].str(), cleaned, sizeof cleaned, kAnswerChars)) return "bad_text";
    memcpy(s_.answer[pid], cleaned, sizeof cleaned);
    if (allAnswered()) endWrite();
    return nullptr;
  }
  if (act) {
    // {"t":"act","phaseId":n,"answer":k,"target":pid}: "answer k was written by pid".
    if (!msg["answer"].isNumber() || !msg["target"].isNumber()) return "bad_msg";
    if (s_.phase != Phase::Guess) return "not_allowed";
    const int k = msg["answer"].integer(-1);
    const int target = msg["target"].integer(-1);
    if (k < 0 || k >= s_.count || s_.order[k] == pid) return "bad_target";  // not my own answer
    if (!hasPid(s_.seated, target) || target == pid) return "bad_target";
    s_.guess[pid][k] = static_cast<int8_t>(target);
    if (allGuessed()) reveal();
    return nullptr;
  }
  return "not_allowed";
}

// The admin replaces this round's question with their own: the answers so
// far are dropped and the round starts over (new phaseId, full timer).
const char* WhoWrote::onAdmin(const json::Value& msg) {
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

int WhoWrote::topScore() const {
  int best = 0;
  for (int p = 0; p < kMaxPlayers; ++p)
    if (hasPid(s_.seated, p) && s_.score[p] > best) best = s_.score[p];
  return best;
}

bool WhoWrote::won(int pid) const {
  if (s_.phase != Phase::End || !hasPid(s_.seated, pid)) return false;
  const int best = topScore();
  return best > 0 && s_.score[pid] == best;
}

// ---------------------------------------------------------------- views

// While writing, only my own answer is in my view. While guessing, answers
// carry no author; my view marks my own answer and my own guesses. Authors and
// right guesses are public at the reveal.
void WhoWrote::writeView(int viewer, json::Writer& w) const {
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
        .field("guessSec", static_cast<int>(s_.opt.guessSec))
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
    case Phase::Guess:
    case Phase::Reveal: {
      const bool reveal = s_.phase == Phase::Reveal;
      w.key("answers").beginArray();
      for (int k = 0; k < s_.count; ++k) {
        const int author = s_.order[k];
        w.beginObject().field("k", k).field("text", s_.answer[author]);
        if (reveal) {
          w.field("author", author);
          w.key("right").beginArray();
          for (int p = 0; p < kMaxPlayers; ++p)
            if (hasPid(s_.seated, p) && s_.guess[p][k] == author) w.value(p);
          w.endArray();
        } else if (seated) {
          if (author == viewer) w.field("mine", true);
          else w.field("guess", static_cast<int>(s_.guess[viewer][k]));
        }
        w.endObject();
      }
      w.endArray();
      if (!reveal) {
        int done = 0, total = 0;
        for (int p = 0; p < kMaxPlayers; ++p) {
          if (!hasPid(s_.seated, p)) continue;
          ++total;
          bool all = true;
          for (int k = 0; k < s_.count; ++k)
            if (s_.order[k] != p && s_.guess[p][k] < 0) all = false;
          if (all) ++done;
        }
        w.key("progress").beginObject().field("done", done).field("total", total).endObject();
      } else if (seated) {
        w.field("correctMe", static_cast<int>(s_.correct[viewer]));
      }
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

void WhoWrote::privateView(int pid, json::Writer& w) const { writeView(pid, w); }

void WhoWrote::boardView(json::Writer& w) const { writeView(-1, w); }

// ---------------------------------------------------------------- snapshot

std::string WhoWrote::save() const {
  const uint32_t header[2] = {kSaveVersion, static_cast<uint32_t>(sizeof s_)};
  std::string blob(sizeof header + sizeof s_, '\0');
  memcpy(&blob[0], header, sizeof header);
  memcpy(&blob[sizeof header], &s_, sizeof s_);
  return blob;
}

bool WhoWrote::load(const uint8_t* data, size_t len) {
  uint32_t header[2];
  if (data == nullptr || len != sizeof header + sizeof(State)) return false;
  memcpy(header, data, sizeof header);
  if (header[0] != kSaveVersion || header[1] != sizeof(State)) return false;
  // On the heap: the state is about 3 KB and this may run on a small task stack.
  std::unique_ptr<State> copy(new State);
  State& s = *copy;
  memcpy(&s, data + sizeof header, sizeof s);
  if (s.phase > Phase::End || s.prompt >= kPrompts || s.count > kMaxPlayers) return false;
  if (s.opt.rounds < 3 || s.opt.rounds > 10 || s.round < 1 || s.round > s.opt.rounds) return false;
  if (s.question[sizeof s.question - 1] != '\0') return false;
  for (int p = 0; p < kMaxPlayers; ++p) {
    if (s.answer[p][sizeof s.answer[p] - 1] != '\0') return false;
    if (s.order[p] < kNone || s.order[p] >= kMaxPlayers || (p < s.count && s.order[p] < 0)) return false;
    for (int k = 0; k < kMaxPlayers; ++k)
      if (s.guess[p][k] < kNone || s.guess[p][k] >= kMaxPlayers) return false;
  }
  s_ = s;
  // The phase clock restarts: the state holds no absolute times.
  host_.setTimer(phaseMs());
  return true;
}
