/**
 * @file
 *
 * The number pattern applier of number_format.h.  The root-locale strings were
 * taken from V8 22 (ICU 78) `toLocaleString("und")`, an independent
 * implementation of ECMA-402.
 *
 * Copyright 2026 by Corey Pennycuff
 */

#include "test_helpers.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <ghoti.io/math/number_format.h>

namespace {

GMATH_NumberText T(const char * s) { return GMATH_NumberText{s, std::strlen(s)}; }

GMATH_NumberToken K(GMATH_NumberTokenType type, const char * s = "") {
  return GMATH_NumberToken{type, T(s)};
}

const GMATH_NumberToken kPositive[] = {K(GMATH_TOKEN_NUMBER)};
const GMATH_NumberToken kNegative[] = {K(GMATH_TOKEN_MINUS_SIGN), K(GMATH_TOKEN_NUMBER)};

GMATH_NumberFormat Root() {
  GMATH_NumberFormat f{};
  f.positive = {kPositive, 1};
  f.negative = {kNegative, 2};
  f.decimal = T(".");
  f.group = T(",");
  f.minus_sign = T("-");
  f.plus_sign = T("+");
  f.percent_sign = T("%");
  f.approximately_sign = T("~");
  f.exponent_separator = T("E");
  f.nan = T("NaN");
  f.infinity = T("\xE2\x88\x9E");
  for (uint32_t i = 0; i < 10; i++) {
    f.digits[i] = '0' + i;
  }
  f.primary_grouping = 3;
  f.minimum_grouping_digits = 1;
  return f;
}

/* "type:text|type:text", checked against the cursor at every small capacity. */
std::string Parts(const GMATH_NumberFormat & f, const GMATH_NumberValue & v) {
  size_t length = 0, count = 0;
  EXPECT_EQ(gmath_number_format(&f, &v, nullptr, 0, &length, nullptr, 0, &count), GMATH_OK);
  std::string text(length, '?');
  std::vector<GMATH_NumberPart> parts(count);
  EXPECT_EQ(gmath_number_format(&f, &v, &text[0], length, &length, parts.data(), count, &count), GMATH_OK);
  std::string all;
  for (const GMATH_NumberPart & p : parts) {
    all += (all.empty() ? "" : "|") + std::to_string(p.type) + ":" + text.substr(p.begin, p.end - p.begin);
  }
  for (size_t capacity = GMATH_NUMBER_MIN_CAPACITY; capacity <= 9; capacity++) {
    GMATH_NumberWriter w;
    EXPECT_EQ(gmath_number_format_begin(&w, &f, &v), GMATH_OK);
    std::string pieces;
    bool open = false;
    for (size_t i = 0; i <= length + 1; i++) {
      char buffer[9];
      GMATH_NumberPiece piece;
      EXPECT_EQ(gmath_number_format_next(&w, buffer, capacity, &piece), GMATH_OK);
      if (piece.length == 0) {
        break;
      }
      EXPECT_LE(piece.length, capacity);
      if (!open) {
        pieces += (pieces.empty() ? "" : "|") + std::to_string(piece.type) + ":";
      }
      pieces.append(buffer, piece.length);
      open = !piece.end_of_part;
    }
    EXPECT_EQ(pieces, all) << "capacity " << capacity;
  }
  return all;
}

std::string Text(const GMATH_NumberFormat & f, const GMATH_NumberValue & v) {
  Parts(f, v);
  char text[512];
  size_t length = 0, count = 0;
  EXPECT_EQ(gmath_number_format(&f, &v, text, sizeof text, &length, nullptr, 0, &count), GMATH_OK);
  return std::string(text, length);
}

GMATH_NumberValue Digits(const char * d, int64_t exponent, bool negative = false) {
  GMATH_NumberValue v{};
  v.kind = GMATH_NUMBER_FINITE;
  v.negative = negative;
  v.digits = d;
  v.length = std::strlen(d);
  v.exponent = exponent;
  return v;
}

std::string Default(double x) {
  GMATH_Decimal storage;
  GMATH_NumberValue v;
  EXPECT_EQ(gmath_number_value_default(x, &storage, &v), GMATH_OK);
  GMATH_NumberFormat f = Root();
  return Text(f, v);
}

} // namespace

TEST(NumberFormat, RootDefaultsMatchTheReference) {
  const double inf = std::numeric_limits<double>::infinity();
  EXPECT_EQ(Default(0.0), "0");
  EXPECT_EQ(Default(-0.0), "-0");
  EXPECT_EQ(Default(-0.0001), "-0");
  EXPECT_EQ(Default(0.0005), "0.001");
  EXPECT_EQ(Default(0.00049), "0");
  EXPECT_EQ(Default(1.0005), "1.001");
  EXPECT_EQ(Default(-2.5), "-2.5");
  EXPECT_EQ(Default(0.9995), "1");
  EXPECT_EQ(Default(1999.9999), "2,000");
  EXPECT_EQ(Default(1.25), "1.25");
  EXPECT_EQ(Default(1234.5), "1,234.5");
  EXPECT_EQ(Default(123456789.0), "123,456,789");
  EXPECT_EQ(Default(1e21), "1,000,000,000,000,000,000,000");
  EXPECT_EQ(Default(5e-324), "0");
  EXPECT_EQ(Default(std::nan("")), "NaN");
  EXPECT_EQ(Default(-inf), "-\xE2\x88\x9E");
}

TEST(NumberFormat, PartsAreTyped) {
  GMATH_NumberFormat f = Root();
  EXPECT_EQ(Parts(f, Digits("1234567", -2, true)), "5:-|1:12|2:,|1:345|3:.|4:67");
}

TEST(NumberFormat, GroupingSizesAndTheMinimum) {
  GMATH_NumberFormat f = Root();
  f.secondary_grouping = 2;
  EXPECT_EQ(Text(f, Digits("123456789", 0)), "12,34,56,789");
  f.secondary_grouping = 0;
  f.minimum_grouping_digits = 2;
  EXPECT_EQ(Text(f, Digits("1000", 0)), "1000");
  EXPECT_EQ(Text(f, Digits("10000", 0)), "10,000");
  f.primary_grouping = 0;
  EXPECT_EQ(Text(f, Digits("10000", 0)), "10000");
}

TEST(NumberFormat, DigitsAreShownAsGiven) {
  GMATH_NumberFormat f = Root();
  EXPECT_EQ(Text(f, Digits("000", -2)), "0.00");
  EXPECT_EQ(Text(f, Digits("5", -3)), "0.005");
  EXPECT_EQ(Text(f, Digits("007", 1)), "70");
  GMATH_NumberValue v = Digits("5", 0);
  v.minimum_integer_digits = 5;
  EXPECT_EQ(Text(f, v), "00,005");
}

TEST(NumberFormat, DigitSetsOutsideTheBasicPlaneAndLongText) {
  GMATH_NumberFormat f = Root();
  for (uint32_t i = 0; i < 10; i++) {
    f.digits[i] = 0x1D7CE + i; /* mathematical bold digits, four bytes each */
  }
  const GMATH_NumberToken tokens[] = {K(GMATH_TOKEN_CURRENCY, "a long \xE2\x82\xAC name"), K(GMATH_TOKEN_NUMBER)};
  f.positive = {tokens, 2};
  EXPECT_EQ(Text(f, Digits("12", 0)), "a long \xE2\x82\xAC name\xF0\x9D\x9F\x8F\xF0\x9D\x9F\x90");
}

TEST(NumberFormat, ExponentTokens) {
  GMATH_NumberFormat f = Root();
  const GMATH_NumberToken tokens[] = {K(GMATH_TOKEN_NUMBER), K(GMATH_TOKEN_EXPONENT_SEPARATOR), K(GMATH_TOKEN_EXPONENT)};
  f.positive = {tokens, 3};
  GMATH_NumberValue v = Digits("15", -1);
  v.notation_exponent = -308;
  EXPECT_EQ(Parts(f, v), "1:1|3:.|4:5|12:E|13:-|15:308");
  v.notation_exponent = 0;
  EXPECT_EQ(Text(f, v), "1.5E0");
  v.kind = GMATH_NUMBER_INFINITY;
  EXPECT_EQ(Text(f, v), "\xE2\x88\x9E");
}

TEST(NumberFormat, ExponentWidthAndPlusSign) {
  GMATH_NumberFormat f = Root();
  const GMATH_NumberToken tokens[] = {K(GMATH_TOKEN_EXPONENT)};
  f.positive = {tokens, 1};
  f.minimum_exponent_digits = 3;
  f.exponent_plus_sign = true;
  GMATH_NumberValue v = Digits("1", 0);
  v.notation_exponent = 7;
  EXPECT_EQ(Parts(f, v), "14:+|15:007");
  v.notation_exponent = -1234;
  EXPECT_EQ(Parts(f, v), "13:-|15:1234");
}

TEST(NumberFormat, Utf16CountsCodeUnits) {
  auto W = [](const char16_t * s) {
    return GMATH_NumberText{s, std::char_traits<char16_t>::length(s)};
  };
  GMATH_NumberFormat f = Root();
  const GMATH_NumberToken tokens[] = {{GMATH_TOKEN_CURRENCY, W(u"a\U0001F4B0b\U0001F4B0")}, {GMATH_TOKEN_NUMBER, {nullptr, 0}}};
  f.encoding = GMATH_ENCODING_UTF16;
  f.positive = {tokens, 2};
  f.decimal = W(u",");
  f.group = W(u"\u00A0");
  for (uint32_t i = 0; i < 10; i++) {
    f.digits[i] = 0x1D7CE + i;
  }
  GMATH_NumberValue v = Digits("12345", -1);
  const std::u16string want = u"a\U0001F4B0b\U0001F4B0\U0001D7CF\u00A0\U0001D7D0\U0001D7D1\U0001D7D2,\U0001D7D3";
  std::u16string text(64, u'?');
  GMATH_NumberPart parts[8];
  size_t length = 0, count = 0;
  ASSERT_EQ(gmath_number_format(&f, &v, &text[0], text.size(), &length, parts, 8, &count), GMATH_OK);
  EXPECT_EQ(text.substr(0, length), want);
  ASSERT_EQ(count, 6u);
  EXPECT_EQ(parts[0].end, 6u);
  EXPECT_EQ(parts[5].end, want.size());
  for (size_t capacity = GMATH_NUMBER_MIN_CAPACITY; capacity <= 9; capacity++) {
    GMATH_NumberWriter w;
    ASSERT_EQ(gmath_number_format_begin(&w, &f, &v), GMATH_OK);
    std::u16string pieces;
    for (size_t i = 0; i <= want.size(); i++) {
      char16_t buffer[9];
      GMATH_NumberPiece piece;
      ASSERT_EQ(gmath_number_format_next(&w, buffer, capacity, &piece), GMATH_OK);
      if (piece.length == 0) {
        break;
      }
      ASSERT_LE(piece.length, capacity);
      EXPECT_FALSE(buffer[0] >= 0xDC00 && buffer[0] <= 0xDFFF) << "capacity " << capacity;
      pieces.append(buffer, piece.length);
    }
    EXPECT_EQ(pieces, want) << "capacity " << capacity;
  }
}

TEST(NumberFormat, RefusesBadArguments) {
  GMATH_NumberFormat f = Root();
  GMATH_NumberValue v = Digits("1", 0);
  GMATH_NumberWriter w;
  EXPECT_EQ(gmath_number_format_begin(nullptr, &f, &v), GMATH_ERR_INVALID);
  GMATH_NumberValue bad = Digits("1x", 0);
  EXPECT_EQ(gmath_number_format_begin(&w, &f, &bad), GMATH_ERR_INVALID);
  bad = Digits("", 0);
  EXPECT_EQ(gmath_number_format_begin(&w, &f, &bad), GMATH_ERR_INVALID);
  GMATH_NumberFormat surrogate = f;
  surrogate.digits[3] = 0xD800;
  EXPECT_EQ(gmath_number_format_begin(&w, &surrogate, &v), GMATH_ERR_INVALID);
  ASSERT_EQ(gmath_number_format_begin(&w, &f, &v), GMATH_OK);
  char buffer[4];
  GMATH_NumberPiece piece;
  EXPECT_EQ(gmath_number_format_next(&w, buffer, 3, &piece), GMATH_ERR_INVALID);
  size_t length = 0, count = 0;
  EXPECT_EQ(gmath_number_format(&f, &v, buffer, 0, &length, nullptr, 0, &count), GMATH_ERR_LIMIT);
  EXPECT_EQ(length, 1u);
  EXPECT_EQ(count, 1u);
}

int main(int argc, char ** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
