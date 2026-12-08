#include "text.h"

#include <cstdint>
#include <cstring>

namespace text {

namespace {

// Length of the UTF-8 sequence starting at p (1-4), or 0 if it is invalid
// (bad lead byte, missing continuation, overlong, surrogate, > U+10FFFF).
size_t seqLen(const unsigned char* p) {
  const unsigned char c = p[0];
  if (c < 0x80) return 1;
  size_t n;
  uint32_t cp;
  if ((c & 0xE0) == 0xC0) n = 2, cp = c & 0x1F;
  else if ((c & 0xF0) == 0xE0) n = 3, cp = c & 0x0F;
  else if ((c & 0xF8) == 0xF0) n = 4, cp = c & 0x07;
  else return 0;
  for (size_t i = 1; i < n; ++i) {
    if ((p[i] & 0xC0) != 0x80) return 0;
    cp = cp << 6 | (p[i] & 0x3F);
  }
  if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000)) return 0;
  if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return 0;
  return n;
}

// Folds one two-byte Latin character (lead 0xC3, 0xC4 or 0xC5) to an ASCII
// letter, or returns 0 if it is not one we fold.
char foldLatin(unsigned char lead, unsigned char cont) {
  const unsigned cp = (lead & 0x1Fu) << 6 | (cont & 0x3Fu);
  if (cp >= 0xC0 && cp <= 0xFF) {  // Latin-1 letters: À..ÿ
    static const char kMap[] =
        "aaaaaaaceeeeiiii"   // C0-CF: À Á Â Ã Ä Å Æ Ç È É Ê Ë Ì Í Î Ï
        "dnooooo_ouuuuy_s"   // D0-DF: Ð Ñ Ò Ó Ô Õ Ö × Ø Ù Ú Û Ü Ý Þ ß
        "aaaaaaaceeeeiiii"   // E0-EF
        "dnooooo_ouuuuy_y";  // F0-FF
    const char c = kMap[cp - 0xC0];
    return c == '_' ? 0 : c;
  }
  switch (cp) {
    case 0x11E: case 0x11F: return 'g';  // Ğ ğ
    case 0x130: case 0x131: return 'i';  // İ ı
    case 0x15E: case 0x15F: return 's';  // Ş ş
    default: return 0;
  }
}

}  // namespace

bool clean(const char* in, char* out, size_t outSize, size_t maxChars) {
  if (out == nullptr || outSize == 0) return false;
  memset(out, 0, outSize);  // NUL-padded: callers copy whole buffers into saved state
  if (in == nullptr) return false;
  const auto* p = reinterpret_cast<const unsigned char*>(in);
  size_t len = 0, chars = 0;
  bool space = false;  // a space is pending (written only before the next character)
  while (*p) {
    const size_t n = seqLen(p);
    if (n == 0) {
      memset(out, 0, outSize);
      return false;
    }
    if (n == 1 && (*p <= 0x20 || *p == 0x7F)) {  // whitespace and control characters
      space = len > 0;
      ++p;
      continue;
    }
    const size_t need = n + (space ? 1 : 0);
    if (chars + (space ? 1 : 0) + 1 > maxChars || len + need >= outSize) break;
    if (space) out[len++] = ' ', ++chars;
    memcpy(out + len, p, n);
    len += n;
    ++chars;
    space = false;
    p += n;
  }
  out[len] = '\0';
  return len > 0;
}

void fold(const char* in, char* out, size_t outSize) {
  if (out == nullptr || outSize == 0) return;
  size_t len = 0;
  bool space = false;
  const auto* p = reinterpret_cast<const unsigned char*>(in ? in : "");
  auto put = [&](const unsigned char* bytes, size_t n) {
    if (space && len > 0 && len + 1 < outSize) out[len++] = ' ';
    space = false;
    if (len + n < outSize) {
      memcpy(out + len, bytes, n);
      len += n;
    }
  };
  while (*p) {
    size_t n = seqLen(p);
    if (n == 0) n = 1;  // clean() already rejected invalid text; be safe anyway
    if (n == 1) {
      unsigned char c = *p;
      if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
      if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) put(&c, 1);
      else space = true;
    } else if (n == 2) {
      const char f = foldLatin(p[0], p[1]);
      if (f) {
        const unsigned char c = static_cast<unsigned char>(f);
        put(&c, 1);
      } else {
        put(p, n);
      }
    } else {
      put(p, n);
    }
    p += n;
  }
  out[len] = '\0';
}

}  // namespace text
