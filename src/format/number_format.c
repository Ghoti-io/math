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
 * @file number_format.c
 *
 * The number pattern applier of number_format.h.
 */

#include <ghoti.io/math/number_format.h>

#include <string.h>

#define EXPONENT_RANGE (INT64_C(1) << 31)

/* What the current token is writing.  A number is its integer groups and
 * separators, then the decimal separator and the fraction; an exponent is its
 * sign and then its digits. */
enum { STEP_FIRST = 0, STEP_GROUP, STEP_DECIMAL, STEP_FRACTION, STEP_DIGITS };

static bool text_ok(const GMATH_NumberText * t) {
  return t->data != NULL || t->length == 0;
}

static bool pattern_ok(const GMATH_NumberPattern * p) {
  if (p->tokens == NULL && p->count != 0) {
    return false;
  }
  for (size_t i = 0; i < p->count; i++) {
    if ((unsigned) p->tokens[i].type >= GMATH_TOKEN_COUNT || !text_ok(&p->tokens[i].text)) {
      return false;
    }
  }
  return true;
}

static bool format_ok(const GMATH_NumberFormat * f) {
  const GMATH_NumberText * symbols[] = {&f->decimal, &f->group, &f->minus_sign, &f->plus_sign,
      &f->percent_sign, &f->approximately_sign, &f->exponent_separator, &f->nan, &f->infinity};
  for (size_t i = 0; i < sizeof symbols / sizeof symbols[0]; i++) {
    if (!text_ok(symbols[i])) {
      return false;
    }
  }
  for (size_t i = 0; i < 10; i++) {
    uint32_t c = f->digits[i];
    if (c > 0x10FFFFu || (c >= 0xD800u && c <= 0xDFFFu)) {
      return false;
    }
  }
  return pattern_ok(&f->positive) && pattern_ok(&f->negative);
}

GMATH_Result gmath_number_format_begin(GMATH_NumberWriter * writer,
    const GMATH_NumberFormat * format, const GMATH_NumberValue * value) {
  if (writer == NULL || format == NULL || value == NULL || (unsigned) value->kind > GMATH_NUMBER_INFINITY ||
      (unsigned) format->encoding > GMATH_ENCODING_UTF16 || !format_ok(format)) {
    return GMATH_ERR_INVALID;
  }
  GMATH_NumberWriter w;
  memset(&w, 0, sizeof w);
  w.format = format;
  w.value = *value;
  if (value->kind == GMATH_NUMBER_FINITE) {
    if (value->digits == NULL || value->length == 0 || value->length > (size_t) PTRDIFF_MAX ||
        value->exponent < -EXPONENT_RANGE || value->exponent > EXPONENT_RANGE) {
      return GMATH_ERR_INVALID;
    }
    size_t first = value->length;
    for (size_t i = 0; i < value->length; i++) {
      char c = value->digits[i];
      if (c < '0' || c > '9') {
        return GMATH_ERR_INVALID;
      }
      if (c != '0' && first == value->length) {
        first = i;
      }
    }
    /* The power of ten just above the first digit: the integer digits the
     * digits themselves supply (none when it is not positive). */
    int64_t point = (int64_t) value->length + value->exponent;
    uint64_t own = 0;
    if (first < value->length && point > (int64_t) first) {
      own = (uint64_t) (point - (int64_t) first);
    }
    uint64_t least = value->minimum_integer_digits == 0 ? 1 : value->minimum_integer_digits;
    w.first = first;
    w.integer = own > least ? own : least;
    w.fraction = value->exponent < 0 ? (uint64_t) -value->exponent : 0;
  }
  *writer = w;
  return GMATH_OK;
}

static size_t unit_size(const GMATH_NumberFormat * f) {
  return f->encoding == GMATH_ENCODING_UTF16 ? sizeof(uint16_t) : 1;
}

/* A code point's code units in the format's encoding, written from unit `at`
 * of `out` when they fit below `capacity`; 0 when they do not. */
static size_t put_code_point(const GMATH_NumberFormat * f, uint32_t c, void * out,
    size_t at, size_t capacity) {
  if (f->encoding == GMATH_ENCODING_UTF16) {
    uint16_t units[2];
    size_t n = 1;
    if (c < 0x10000u) {
      units[0] = (uint16_t) c;
    } else {
      units[0] = (uint16_t) (0xD800u | ((c - 0x10000u) >> 10));
      units[1] = (uint16_t) (0xDC00u | ((c - 0x10000u) & 0x3FFu));
      n = 2;
    }
    if (n > capacity - at) {
      return 0;
    }
    memcpy((uint16_t *) out + at, units, n * sizeof units[0]);
    return n;
  }
  unsigned char bytes[4];
  size_t n;
  if (c < 0x80u) {
    bytes[0] = (unsigned char) c;
    n = 1;
  } else if (c < 0x800u) {
    bytes[0] = (unsigned char) (0xC0u | (c >> 6));
    bytes[1] = (unsigned char) (0x80u | (c & 0x3Fu));
    n = 2;
  } else if (c < 0x10000u) {
    bytes[0] = (unsigned char) (0xE0u | (c >> 12));
    bytes[1] = (unsigned char) (0x80u | ((c >> 6) & 0x3Fu));
    bytes[2] = (unsigned char) (0x80u | (c & 0x3Fu));
    n = 3;
  } else {
    bytes[0] = (unsigned char) (0xF0u | (c >> 18));
    bytes[1] = (unsigned char) (0x80u | ((c >> 12) & 0x3Fu));
    bytes[2] = (unsigned char) (0x80u | ((c >> 6) & 0x3Fu));
    bytes[3] = (unsigned char) (0x80u | (c & 0x3Fu));
    n = 4;
  }
  if (n > capacity - at) {
    return 0;
  }
  memcpy((unsigned char *) out + at, bytes, n);
  return n;
}

/* The digit at the power of ten `power` of a finite value. */
static unsigned digit_at(const GMATH_NumberWriter * w, int64_t power) {
  int64_t index = (int64_t) w->value.length + w->value.exponent - 1 - power;
  if (index < 0 || index >= (int64_t) w->value.length) {
    return 0;
  }
  return (unsigned) (w->value.digits[index] - '0');
}

/* Digits of the powers high, high - 1, ... for `count` of them, from
 * w->done on; true when the last has been written. */
static bool put_digits(GMATH_NumberWriter * w, int64_t high, uint64_t count,
    void * buffer, size_t capacity, size_t * length) {
  while (w->done < count) {
    size_t n = put_code_point(w->format, w->format->digits[digit_at(w, high - (int64_t) w->done)], buffer, *length, capacity);
    if (n == 0) {
      return false;
    }
    *length += n;
    w->done++;
  }
  w->done = 0;
  return true;
}

/* Whether the unit at `at` continues the code point before it. */
static bool continues(const GMATH_NumberFormat * f, const void * data, size_t at) {
  if (f->encoding == GMATH_ENCODING_UTF16) {
    return (((const uint16_t *) data)[at] & 0xFC00u) == 0xDC00u;
  }
  return (((const unsigned char *) data)[at] & 0xC0u) == 0x80u;
}

/* The caller's text from w->done on, cut between code points. */
static bool put_text(GMATH_NumberWriter * w, const GMATH_NumberText * t,
    void * buffer, size_t capacity, size_t * length) {
  size_t left = t->length - (size_t) w->done;
  size_t take = left < capacity ? left : capacity;
  if (take < left) {
    size_t cut = take;
    while (cut > 0 && continues(w->format, t->data, (size_t) w->done + cut)) {
      cut--;
    }
    take = cut > 0 ? cut : take; /* ill-formed: cut where the buffer ends */
  }
  if (take > 0) {
    size_t unit = unit_size(w->format);
    memcpy(buffer, (const unsigned char *) t->data + (size_t) w->done * unit, take * unit);
  }
  *length = take;
  w->done += take;
  if ((size_t) w->done < t->length) {
    return false;
  }
  w->done = 0;
  return true;
}

/* How many integer digits the group starting `left` digits above the point
 * holds, and whether the integer part is grouped at all. */
static uint64_t group_size(const GMATH_NumberWriter * w, uint64_t left) {
  const GMATH_NumberFormat * f = w->format;
  uint64_t primary = f->primary_grouping;
  uint64_t least = f->minimum_grouping_digits == 0 ? 1 : f->minimum_grouping_digits;
  if (primary == 0 || w->integer < primary + least || left <= primary) {
    return left;
  }
  uint64_t secondary = f->secondary_grouping == 0 ? primary : f->secondary_grouping;
  uint64_t rest = (left - primary) % secondary;
  return rest == 0 ? secondary : rest;
}

static void next_token(GMATH_NumberWriter * w) {
  w->token++;
  w->step = STEP_FIRST;
  w->done = 0;
  w->position = 0;
}

GMATH_Result gmath_number_format_next(GMATH_NumberWriter * w, void * buffer,
    size_t capacity, GMATH_NumberPiece * piece) {
  if (w == NULL || w->format == NULL || buffer == NULL || piece == NULL || capacity < GMATH_NUMBER_MIN_CAPACITY) {
    return GMATH_ERR_INVALID;
  }
  const GMATH_NumberFormat * f = w->format;
  const GMATH_NumberValue * v = &w->value;
  const GMATH_NumberPattern * p = v->negative && v->kind != GMATH_NUMBER_NAN ? &f->negative : &f->positive;
  bool finite = v->kind == GMATH_NUMBER_FINITE;
  size_t length = 0;
  while (w->token < p->count) {
    const GMATH_NumberToken * t = &p->tokens[w->token];
    const GMATH_NumberText * text = &t->text;
    GMATH_NumberPartType type = GMATH_PART_LITERAL;
    bool ended = true;
    switch (t->type) {
      case GMATH_TOKEN_LITERAL: break;
      case GMATH_TOKEN_CURRENCY: type = GMATH_PART_CURRENCY; break;
      case GMATH_TOKEN_UNIT: type = GMATH_PART_UNIT; break;
      case GMATH_TOKEN_COMPACT: type = GMATH_PART_COMPACT; break;
      case GMATH_TOKEN_MINUS_SIGN: type = GMATH_PART_MINUS_SIGN; text = &f->minus_sign; break;
      case GMATH_TOKEN_PLUS_SIGN: type = GMATH_PART_PLUS_SIGN; text = &f->plus_sign; break;
      case GMATH_TOKEN_PERCENT_SIGN: type = GMATH_PART_PERCENT_SIGN; text = &f->percent_sign; break;
      case GMATH_TOKEN_APPROXIMATELY_SIGN: type = GMATH_PART_APPROXIMATELY_SIGN; text = &f->approximately_sign; break;
      case GMATH_TOKEN_EXPONENT_SEPARATOR:
        if (!finite) {
          next_token(w);
          continue;
        }
        type = GMATH_PART_EXPONENT_SEPARATOR;
        text = &f->exponent_separator;
        break;
      case GMATH_TOKEN_NUMBER:
        if (!finite) {
          type = v->kind == GMATH_NUMBER_NAN ? GMATH_PART_NAN : GMATH_PART_INFINITY;
          text = v->kind == GMATH_NUMBER_NAN ? &f->nan : &f->infinity;
          break;
        }
        if (w->step == STEP_FIRST) {
          uint64_t left = w->integer - w->position;
          uint64_t group = group_size(w, left);
          type = GMATH_PART_INTEGER;
          ended = put_digits(w, (int64_t) left - 1, group, buffer, capacity, &length);
          if (ended) {
            w->position += group;
            if (w->position < w->integer) {
              w->step = STEP_GROUP;
            } else if (w->fraction != 0) {
              w->step = STEP_DECIMAL;
            } else {
              next_token(w);
            }
          }
        } else if (w->step == STEP_GROUP) {
          type = GMATH_PART_GROUP;
          ended = put_text(w, &f->group, buffer, capacity, &length);
          if (ended) {
            w->step = STEP_FIRST;
          }
        } else if (w->step == STEP_DECIMAL) {
          type = GMATH_PART_DECIMAL;
          ended = put_text(w, &f->decimal, buffer, capacity, &length);
          if (ended) {
            w->step = STEP_FRACTION;
          }
        } else {
          type = GMATH_PART_FRACTION;
          ended = put_digits(w, -1, w->fraction, buffer, capacity, &length);
          if (ended) {
            next_token(w);
          }
        }
        if (length == 0) {
          continue; /* an empty separator */
        }
        *piece = (GMATH_NumberPiece) {type, length, ended};
        return GMATH_OK;
      case GMATH_TOKEN_EXPONENT: {
        if (!finite) {
          next_token(w);
          continue;
        }
        if (w->step == STEP_FIRST) {
          bool negative = v->notation_exponent < 0;
          const GMATH_NumberText * sign = negative ? &f->minus_sign : &f->plus_sign;
          if (negative || f->exponent_plus_sign) {
            /* The sign is its own part; the digits follow it. */
            ended = put_text(w, sign, buffer, capacity, &length);
            if (ended) {
              w->step = STEP_DIGITS;
            }
            if (length != 0) {
              *piece = (GMATH_NumberPiece) {negative ? GMATH_PART_EXPONENT_MINUS_SIGN : GMATH_PART_EXPONENT_PLUS_SIGN, length, ended};
              return GMATH_OK;
            }
          } else {
            w->step = STEP_DIGITS;
          }
          continue;
        }
        uint64_t magnitude = v->notation_exponent < 0 ? 0u - (uint64_t) v->notation_exponent : (uint64_t) v->notation_exponent;
        uint8_t reversed[20];
        size_t count = 0;
        do {
          reversed[count++] = (uint8_t) (magnitude % 10u);
          magnitude /= 10u;
        } while (magnitude != 0);
        uint64_t total = count > f->minimum_exponent_digits ? count : f->minimum_exponent_digits;
        while (w->done < total) {
          uint64_t from_right = total - 1 - w->done;
          unsigned digit = from_right < count ? reversed[from_right] : 0;
          size_t n = put_code_point(f, f->digits[digit], buffer, length, capacity);
          if (n == 0) {
            *piece = (GMATH_NumberPiece) {GMATH_PART_EXPONENT_INTEGER, length, false};
            return GMATH_OK;
          }
          length += n;
          w->done++;
        }
        next_token(w);
        *piece = (GMATH_NumberPiece) {GMATH_PART_EXPONENT_INTEGER, length, true};
        return GMATH_OK;
      }
      case GMATH_TOKEN_COUNT:
      default: return GMATH_ERR_INVALID;
    }
    ended = put_text(w, text, buffer, capacity, &length);
    if (ended) {
      next_token(w);
    }
    if (length == 0) {
      continue; /* an empty part is not reported */
    }
    *piece = (GMATH_NumberPiece) {type, length, ended};
    return GMATH_OK;
  }
  *piece = (GMATH_NumberPiece) {GMATH_PART_LITERAL, 0, true};
  return GMATH_OK;
}

GMATH_Result gmath_number_format(const GMATH_NumberFormat * format,
    const GMATH_NumberValue * value, void * text, size_t text_capacity,
    size_t * text_length, GMATH_NumberPart * parts, size_t part_capacity,
    size_t * part_count) {
  GMATH_NumberWriter w;
  if (text_length == NULL || part_count == NULL || (text == NULL && text_capacity != 0) || (parts == NULL && part_capacity != 0)) {
    return GMATH_ERR_INVALID;
  }
  GMATH_Result r = gmath_number_format_begin(&w, format, value);
  if (r != GMATH_OK) {
    return r;
  }
  size_t length = 0;
  size_t count = 0;
  bool open = false;
  bool fits = true;
  for (;;) {
    uint16_t chunk[64]; /* holds 64 units of either encoding */
    GMATH_NumberPiece piece;
    r = gmath_number_format_next(&w, chunk, 64, &piece);
    if (r != GMATH_OK) {
      return r;
    }
    if (piece.length == 0) {
      break;
    }
    if (piece.length > SIZE_MAX - length) {
      return GMATH_ERR_LIMIT;
    }
    if (text != NULL) {
      if (piece.length <= text_capacity && length <= text_capacity - piece.length) {
        size_t unit = unit_size(format);
        memcpy((unsigned char *) text + length * unit, chunk, piece.length * unit);
      } else {
        fits = false;
      }
    }
    if (!open) {
      if (count < part_capacity) {
        parts[count].type = piece.type;
        parts[count].begin = length;
      }
      count++;
    }
    length += piece.length;
    if (count <= part_capacity) {
      parts[count - 1].end = length;
    }
    open = !piece.end_of_part;
  }
  *text_length = length;
  *part_count = count;
  return fits && (parts == NULL || count <= part_capacity) ? GMATH_OK : GMATH_ERR_LIMIT;
}

GMATH_Result gmath_number_value_default(double x, GMATH_Decimal * storage,
    GMATH_NumberValue * out) {
  if (storage == NULL || out == NULL) {
    return GMATH_ERR_INVALID;
  }
  GMATH_NumberValue v;
  memset(&v, 0, sizeof v);
  uint64_t bits;
  memcpy(&bits, &x, sizeof bits);
  v.negative = (bits >> 63) != 0;
  if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
    if ((bits << 12) != 0) {
      v.kind = GMATH_NUMBER_NAN;
      v.negative = false;
    } else {
      v.kind = GMATH_NUMBER_INFINITY;
    }
    *out = v;
    return GMATH_OK;
  }
  GMATH_Result r = gmath_decimal_shortest(x, storage);
  if (r != GMATH_OK) {
    return r;
  }
  char * digits = storage->digits;
  size_t length = storage->length;
  int exponent = storage->exponent;
  if (exponent < -3) {
    size_t drop = (size_t) (-3 - exponent);
    /* The first digit dropped decides: at 5 or more the tail is at least half,
     * and a tie goes away from zero. */
    bool up = drop <= length && digits[length - drop] >= '5';
    length = drop < length ? length - drop : 0;
    exponent = -3;
    while (up && length > 0 && digits[length - 1] == '9') {
      length--; /* a carried 9 becomes a zero, which is trailing */
      exponent++;
    }
    if (up && length > 0) {
      digits[length - 1]++;
    } else if (up) {
      digits[length++] = '1';
    }
    while (length > 0 && digits[length - 1] == '0') {
      length--;
      exponent++;
    }
    if (length == 0) {
      digits[length++] = '0';
      exponent = 0;
    }
    digits[length] = '\0';
    storage->length = length;
    storage->exponent = exponent;
  }
  v.digits = digits;
  v.length = length;
  v.exponent = exponent;
  *out = v;
  return GMATH_OK;
}
