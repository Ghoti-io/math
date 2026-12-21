/*
 * SPDX-License-Identifier: LGPL-3.0-only
 *
 * Copyright (C) 2026 Corey Pennycuff
 *
 * This file is part of Ghoti.io Math.
 *
 * Ghoti.io Math is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * Ghoti.io Math is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU Lesser General Public
 * License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/**
 * @file number_format.h
 *
 * One number pattern applier.  It takes a pattern, the symbols, the digit set
 * and the grouping sizes as arguments, and a number that has already been
 * rounded to the digits that are to be shown, and writes the text as typed
 * parts (the part types of ECMA-402).  It holds no locale data and reads no
 * locale: every string it writes is the caller's.
 *
 * It does not round, choose a pattern for a locale, a currency or a compact
 * magnitude, or decide whether a sign is shown beyond taking the positive or
 * the negative pattern.  See documentation/design.md, "Number patterns".
 *
 * A format is UTF-8 or UTF-16 (::GMATH_NumberEncoding).  Every text, buffer,
 * capacity, length and offset is counted in that encoding's code units: bytes
 * for UTF-8, `uint16_t` in the machine's byte order for UTF-16.  The caller's
 * strings are copied as they are, and digits are written as the code points
 * given, in that encoding.  Nothing is allocated.
 */

#ifndef GHOTI_IO_GMATH_NUMBER_FORMAT_H
#define GHOTI_IO_GMATH_NUMBER_FORMAT_H

#include <ghoti.io/math/core.h>
#include <ghoti.io/math/decimal.h>
#include <ghoti.io/math/macros.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The type of one part of the output, named as ECMA-402 names them. */
typedef enum {
  GMATH_PART_LITERAL = 0,
  GMATH_PART_INTEGER,            ///< A run of integer digits (one group).
  GMATH_PART_GROUP,              ///< The grouping separator.
  GMATH_PART_DECIMAL,            ///< The decimal separator.
  GMATH_PART_FRACTION,           ///< The fraction digits.
  GMATH_PART_MINUS_SIGN,
  GMATH_PART_PLUS_SIGN,
  GMATH_PART_PERCENT_SIGN,
  GMATH_PART_APPROXIMATELY_SIGN,
  GMATH_PART_CURRENCY,
  GMATH_PART_UNIT,
  GMATH_PART_COMPACT,
  GMATH_PART_EXPONENT_SEPARATOR,
  GMATH_PART_EXPONENT_MINUS_SIGN,
  GMATH_PART_EXPONENT_PLUS_SIGN,
  GMATH_PART_EXPONENT_INTEGER,
  GMATH_PART_NAN,
  GMATH_PART_INFINITY,
  GMATH_PART_COUNT               ///< Number of part types; not itself one.
} GMATH_NumberPartType;

/** What one token of a pattern writes. */
typedef enum {
  GMATH_TOKEN_LITERAL = 0,       ///< The token's text.
  /** The number: integer, group, decimal and fraction, or nan or infinity. */
  GMATH_TOKEN_NUMBER,
  GMATH_TOKEN_MINUS_SIGN,        ///< The minus symbol.
  GMATH_TOKEN_PLUS_SIGN,         ///< The plus symbol.
  GMATH_TOKEN_PERCENT_SIGN,      ///< The percent (or per mille) symbol.
  GMATH_TOKEN_APPROXIMATELY_SIGN,///< The approximately symbol.
  GMATH_TOKEN_CURRENCY,          ///< The token's text, typed currency.
  GMATH_TOKEN_UNIT,              ///< The token's text, typed unit.
  GMATH_TOKEN_COMPACT,           ///< The token's text, typed compact.
  /** The exponent separator symbol; nothing for NaN and infinity. */
  GMATH_TOKEN_EXPONENT_SEPARATOR,
  /**
   * The value's `notation_exponent`: its sign (the minus symbol, or the plus
   * symbol when the format asks for it), then its digits, ungrouped; nothing
   * for NaN and infinity.
   */
  GMATH_TOKEN_EXPONENT,
  GMATH_TOKEN_COUNT              ///< Number of token types; not itself one.
} GMATH_NumberTokenType;

/** The encoding of a format's texts and of the output. */
typedef enum {
  GMATH_ENCODING_UTF8 = 0,  ///< Code units are bytes (`char`).
  GMATH_ENCODING_UTF16      ///< Code units are `uint16_t`, machine byte order.
} GMATH_NumberEncoding;

/**
 * The caller's text: @p length code units of the format's encoding, so @p data
 * is a `char` or a `uint16_t` array.  It may be NULL when @p length is 0.
 */
typedef struct GMATH_NumberText {
  const void * data;
  size_t length;
} GMATH_NumberText;

/** One token; @p text is read only for the types that say they write it. */
typedef struct GMATH_NumberToken {
  GMATH_NumberTokenType type;
  GMATH_NumberText text;
} GMATH_NumberToken;

/** A pattern: its tokens in output order. */
typedef struct GMATH_NumberPattern {
  const GMATH_NumberToken * tokens;
  size_t count;
} GMATH_NumberPattern;

/** Everything about a format that does not depend on the number. */
typedef struct GMATH_NumberFormat {
  GMATH_NumberEncoding encoding;  ///< Of every text here and of the output.
  GMATH_NumberPattern positive;   ///< Used unless the value is negative.
  GMATH_NumberPattern negative;   ///< Used when it is (never for NaN).
  GMATH_NumberText decimal;
  GMATH_NumberText group;
  GMATH_NumberText minus_sign;
  GMATH_NumberText plus_sign;
  GMATH_NumberText percent_sign;
  GMATH_NumberText approximately_sign;
  GMATH_NumberText exponent_separator;
  GMATH_NumberText nan;
  GMATH_NumberText infinity;
  /** The code points of 0 to 9; Unicode scalar values, any plane. */
  uint32_t digits[10];
  /** Digits in the group next to the decimal point; 0 for no grouping. */
  uint32_t primary_grouping;
  /** Digits in each further group; 0 for the same as primary_grouping. */
  uint32_t secondary_grouping;
  /**
   * @brief The integer part is grouped only when it has at least
   * `primary_grouping + minimum_grouping_digits` digits.
   *
   * CLDR's `minimumGroupingDigits`; 0 is treated as 1.  ECMA-402's
   * `useGrouping` "auto" is the locale's value, "min2" is the greater of 2 and
   * it, "always" is 1, and false is a primary_grouping of 0.
   */
  uint32_t minimum_grouping_digits;
  /** The exponent has at least this many digits; 0 means 1 (CLDR's "E00"). */
  uint32_t minimum_exponent_digits;
  /** Write the plus symbol before an exponent that is not negative ("E+0"). */
  bool exponent_plus_sign;
} GMATH_NumberFormat;

/** What kind of number a value is. */
typedef enum {
  GMATH_NUMBER_FINITE = 0,
  GMATH_NUMBER_NAN,
  GMATH_NUMBER_INFINITY
} GMATH_NumberClass;

/**
 * A rounded number.  A finite one is `digits * 10^exponent`, shown as it is
 * given: a negative exponent is that many fraction digits, trailing zeros
 * included; leading zeros of @p digits are not shown.
 */
typedef struct GMATH_NumberValue {
  GMATH_NumberClass kind;
  bool negative;          ///< Selects the negative pattern, for zero too.
  const char * digits;    ///< ASCII '0' to '9'; read only when finite.
  size_t length;          ///< At least 1 when finite.
  /** From -2^31 to 2^31. */
  int64_t exponent;
  /** Zeros are added in front up to this many integer digits; 0 means 1. */
  uint32_t minimum_integer_digits;
  /** What ::GMATH_TOKEN_EXPONENT writes (scientific, engineering, compact). */
  int64_t notation_exponent;
} GMATH_NumberValue;

/**
 * The state of one application, written by ::gmath_number_format_begin.  Its
 * members are the library's.  It points at the format and the value's digits,
 * which must not change until the last piece is written; it may be copied.
 */
typedef struct GMATH_NumberWriter {
  const GMATH_NumberFormat * format;
  GMATH_NumberValue value;
  size_t first;           /* index of the first digit that is shown */
  uint64_t integer;       /* integer digits shown */
  uint64_t fraction;      /* fraction digits shown */
  uint64_t done;          /* digits or bytes of the current part written */
  uint64_t position;      /* integer digits already written */
  size_t token;           /* index of the current token */
  unsigned step;          /* place within the current token */
} GMATH_NumberWriter;

/** One piece of output: all or part of one typed part. */
typedef struct GMATH_NumberPiece {
  GMATH_NumberPartType type;
  size_t length;          ///< Code units written; 0 when nothing is left.
  bool end_of_part;       ///< False when the next piece continues this part.
} GMATH_NumberPiece;

/** The smallest buffer, in code units, ::gmath_number_format_next accepts. */
#define GMATH_NUMBER_MIN_CAPACITY 4

/**
 * @brief Check a format and a value and start writing.
 *
 * The cost is one pass over the pattern's tokens and the value's digits.
 *
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL argument, a token or
 *         class type out of range, a NULL data with a nonzero length or count,
 *         a digit code point that is not a scalar value, a finite value with
 *         no digits or a character that is not one, or an exponent out of
 *         range.  @p writer is written only on success.
 */
GMATH_API GMATH_Result gmath_number_format_begin(
    GMATH_NumberWriter * writer, const GMATH_NumberFormat * format,
    const GMATH_NumberValue * value);

/**
 * @brief Write the next piece into @p buffer.
 *
 * A call does work proportional to @p capacity (plus the pattern's empty
 * tokens), so a caller that bounds its work per call bounds it here, whatever
 * the size of the number.  A part longer than the buffer comes as several
 * pieces, split between code points.  Empty parts are not reported.
 *
 * @return ::GMATH_OK, with `piece->length` 0 once everything has been written;
 *         ::GMATH_ERR_INVALID for a NULL argument or a capacity below
 *         ::GMATH_NUMBER_MIN_CAPACITY.
 */
GMATH_API GMATH_Result gmath_number_format_next(GMATH_NumberWriter * writer,
                                                void * buffer, size_t capacity,
                                                GMATH_NumberPiece * piece);

/** One whole part: code units [begin, end) of the text. */
typedef struct GMATH_NumberPart {
  GMATH_NumberPartType type;
  size_t begin;
  size_t end;
} GMATH_NumberPart;

/**
 * @brief Write the whole text and its parts at once, or measure them.
 *
 * With @p text and @p parts NULL and both capacities 0, only the two counts are
 * written.  The text is not NUL-terminated.
 *
 * @return ::GMATH_OK; ::GMATH_ERR_LIMIT when a buffer that was given is too
 *         small (the counts are written, the buffers' contents are
 *         unspecified); ::GMATH_ERR_INVALID as ::gmath_number_format_begin,
 *         for a NULL count, or for a NULL buffer with a nonzero capacity.
 */
GMATH_API GMATH_Result gmath_number_format(
    const GMATH_NumberFormat * format, const GMATH_NumberValue * value,
    void * text, size_t text_capacity, size_t * text_length,
    GMATH_NumberPart * parts, size_t part_capacity, size_t * part_count);

/**
 * @brief The value ECMA-402 formats for a `double` with default options: the
 * shortest decimal that rounds to @p x, rounded to at most three fraction
 * digits, ties away from zero, with no trailing fraction zeros.
 *
 * ECMA-402 converts a Number through Number::toString before rounding, so
 * 1.0005 gives 1.001 although the `double` is below 1.0005.  (A BigInt needs
 * no call: its digits, exponent 0, are the value.)
 *
 * @param x       Any `double`.
 * @param storage Holds the digits @p out points at; unused for NaN and
 *                infinity.
 * @param out     Receives the value.  A negative zero, or a negative number
 *                that rounds to zero, keeps `negative`.
 * @return ::GMATH_OK; ::GMATH_ERR_INVALID for a NULL @p storage or @p out.
 */
GMATH_API GMATH_Result gmath_number_value_default(double x,
                                                  GMATH_Decimal * storage,
                                                  GMATH_NumberValue * out);

#ifdef __cplusplus
}
#endif

#endif /* GHOTI_IO_GMATH_NUMBER_FORMAT_H */
