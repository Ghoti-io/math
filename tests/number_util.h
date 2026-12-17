/**
 * @file
 *
 * What the tests of the number conversions (testDigits, testSum, testBinary16)
 * share: bit access, the required corpus, and the comma-decimal locale that
 * `make check-number-locale` runs them under.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#ifndef GHOTI_IO_GMATH_TEST_NUMBER_UTIL_H
#define GHOTI_IO_GMATH_TEST_NUMBER_UTIL_H

#include "test_helpers.h"

#include <cfenv>
#include <clocale>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace number_util {

inline uint64_t BitsOf(double d) {
  uint64_t u;
  std::memcpy(&u, &d, sizeof u);
  return u;
}

inline double DoubleOf(uint64_t u) {
  double d;
  std::memcpy(&d, &u, sizeof d);
  return d;
}

/* The lines of NAME.corpus, from GMATH_NUMBER_CORPUS_DIR (a sample drawn with a
 * fresh seed) or the committed directory.  A missing file gives no lines, which
 * the caller's minimum count refuses. */
inline std::vector<std::string> CorpusLines(const char * name) {
  const char * env = std::getenv("GMATH_NUMBER_CORPUS_DIR");
  std::string path = std::string(env && *env ? env : "tests/corpus") + "/" + name + ".corpus";
  std::vector<std::string> lines;
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line)) {
    lines.push_back(line);
  }
  return lines;
}

/* Switch to a locale whose decimal point is a comma.  False when there is
 * none; with GMATH_REQUIRE_COMMA_LOCALE set that is a failure, not a skip. */
inline bool CommaLocale() {
  if (std::setlocale(LC_ALL, "de_DE.UTF-8") == nullptr) {
    return false;
  }
  char text[16];
  std::snprintf(text, sizeof text, "%.1f", 1.5);
  return std::strcmp(text, "1,5") == 0;
}

inline bool CommaLocaleRequired() {
  const char * env = std::getenv("GMATH_REQUIRE_COMMA_LOCALE");
  return env && *env;
}

inline const int kRoundingModes[4] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};

} // namespace number_util

#endif /* GHOTI_IO_GMATH_TEST_NUMBER_UTIL_H */
