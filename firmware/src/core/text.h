#pragma once

// Typed text from phones (answers, the admin's own questions). Portable C++17,
// no ESP-IDF. Everything a phone types is cleaned on the box before any other
// phone sees it, and games store it in fixed char arrays so their state stays
// trivially copyable.

#include <cstddef>

namespace text {

// Cleans `in` into `out` (outSize bytes incl. the NUL): rejects invalid UTF-8,
// turns control characters into spaces, collapses runs of whitespace, trims,
// and cuts at `maxChars` code points (never inside a character, never past
// outSize - 1 bytes). Returns false if nothing is left or the input is not
// valid UTF-8; `out` is then "". The rest of `out` is always NUL-filled, so
// the whole buffer can be copied into saved state.
bool clean(const char* in, char* out, size_t outSize, size_t maxChars);

// Matching key for cleaned text: letters and digits only, lower case, with
// Turkish and common Latin accented letters folded to ASCII (İ I ı i → i,
// ş → s, ğ → g, ü → u, ö → o, ç → c, é → e …); everything else becomes one
// space, trimmed. "  Köpek! " and "kopek" give the same key "kopek". Other
// non-ASCII characters are kept as they are.
void fold(const char* in, char* out, size_t outSize);

}  // namespace text
