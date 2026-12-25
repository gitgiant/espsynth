// In place of ucd-tools and its 150 KB of tables: the words are plain ASCII when they get here (es_words.c).
#pragma once
#include <stdint.h>
static inline uint32_t ucd_toupper(uint32_t c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static inline uint32_t ucd_tolower(uint32_t c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
