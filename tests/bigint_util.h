/**
 * @file
 *
 * What the arbitrary-precision integer tests share: an integer held the way a
 * caller holds one (its own limb vector and a sign), read from and written as
 * the corpus's hexadecimal by code written here (never by the library's own
 * digit conversion, which is under test), and the corpus reader.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#ifndef GHOTI_IO_GMATH_TESTS_BIGINT_UTIL_H
#define GHOTI_IO_GMATH_TESTS_BIGINT_UTIL_H

#include <ghoti.io/math/macros.h>

#include <gtest/gtest.h>

#include <ghoti.io/math/bigint.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace bigtest {

struct Big {
  std::vector<uint32_t> limbs; // canonical: no zero top limb
  bool neg = false;

  GMATH_Int view() const {
    GMATH_Int v;
    v.limbs = limbs.empty() ? nullptr : limbs.data();
    v.count = limbs.size();
    v.negative = neg;
    return v;
  }

  bool operator==(const Big & o) const { return neg == o.neg && limbs == o.limbs; }
};

inline unsigned HexDigit(char c) {
  if (c >= '0' && c <= '9') return unsigned(c - '0');
  if (c >= 'a' && c <= 'f') return unsigned(c - 'a') + 10;
  if (c >= 'A' && c <= 'F') return unsigned(c - 'A') + 10;
  ADD_FAILURE() << "bad hex digit " << c;
  return 0;
}

inline Big FromHex(const std::string & s) {
  Big b;
  size_t start = 0;
  if (!s.empty() && s[0] == '-') {
    b.neg = true;
    start = 1;
  }
  size_t n = s.size() - start;
  b.limbs.assign(n / 8 + 1, 0);
  for (size_t i = 0; i < n; ++i) {
    unsigned v = HexDigit(s[s.size() - 1 - i]);
    b.limbs[i / 8] |= uint32_t(v) << (4 * (i % 8));
  }
  while (!b.limbs.empty() && b.limbs.back() == 0) b.limbs.pop_back();
  if (b.limbs.empty()) b.neg = false;
  return b;
}

inline std::string ToHex(const Big & b) {
  if (b.limbs.empty()) return "0";
  static const char d[] = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < b.limbs.size(); ++i) {
    uint32_t l = b.limbs[i];
    for (int k = 0; k < 8; ++k) {
      s.push_back(d[l & 15]);
      l >>= 4;
    }
  }
  while (s.size() > 1 && s.back() == '0') s.pop_back();
  if (b.neg) s.push_back('-');
  return std::string(s.rbegin(), s.rend());
}

/** A buffer of `n` limbs filled with a pattern, so an unwritten limb shows. */
inline std::vector<uint32_t> Garbage(size_t n) {
  return std::vector<uint32_t>(n, 0xA5A5A5A5u);
}

/** The canonical value a successful call left in a buffer. */
inline Big Result(const GMATH_IntBuf & buf) {
  Big b;
  b.limbs.assign(buf.limbs, buf.limbs + buf.count);
  b.neg = buf.negative;
  return b;
}

inline GMATH_IntBuf Buf(std::vector<uint32_t> & v) {
  GMATH_IntBuf b;
  b.limbs = v.empty() ? nullptr : v.data();
  b.capacity = v.size();
  b.count = 0x7777;
  b.negative = false;
  return b;
}

inline std::string CorpusDir() {
  const char * env = std::getenv("GMATH_BIGINT_CORPUS_DIR");
  return env && *env ? env : "tests/corpus";
}

/** The corpus lines, each split on spaces; a missing file gives none. */
inline std::vector<std::vector<std::string>> ReadCorpus(const std::string & name) {
  std::vector<std::vector<std::string>> rows;
  std::ifstream in(CorpusDir() + "/" + name);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream ss(line);
    std::vector<std::string> f;
    std::string t;
    while (ss >> t) f.push_back(t);
    rows.push_back(f);
  }
  return rows;
}

} // namespace bigtest

#endif /* GHOTI_IO_GMATH_TESTS_BIGINT_UTIL_H */
