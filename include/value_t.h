#pragma once

#include <stdint.h>

typedef struct
{
	uint64_t bits;
} value_t;

// defines a constant to represent null int32_t values in the table
constexpr value_t VALTNAN{0x8000000000000000ULL}; // lsb = 0 -> int32_t, msb = 1 -> invalid number

/* varchar reference layout:
   bit  0      : is_string (1)
   bits 1..6   : column_idx (6)
   bits 7..34  : page_idx (28)
   bits 35..47 : page_offset (13)
   bits 48..63 : string_size (16)
*/

static inline value_t make_varchar(
	uint8_t column_idx,
	uint32_t page_idx,
	uint16_t page_offset,
	uint16_t string_size)
{
	value_t v = {0};
	v.bits |= (uint64_t)1;
	v.bits |= (uint64_t)column_idx << 1;
	v.bits |= (uint64_t)page_idx << 7;
	v.bits |= (uint64_t)page_offset << 35;
	v.bits |= (uint64_t)string_size << 48;
	return v;
}

static inline void resolve_varchar(
	value_t v,
	uint8_t &column_idx,
	uint32_t &page_idx,
	uint16_t &page_offset,
	uint16_t &string_size)
{
	column_idx = (uint8_t)((v.bits >> 1) & 0x000000000000003F);
	page_idx = (uint32_t)((v.bits >> 7) & 0x000000000FFFFFFF);
	page_offset = (uint16_t)((v.bits >> 35) & 0x0000000000001FFF);
	string_size = (uint16_t)((v.bits >> 48) & 0x000000000000FFFF);
}

/* int32 layout:
   bit 0       : is_string (0)
   bits 1..32  : int32 value
*/

static inline value_t make_int32(int32_t x)
{
	value_t v = {0};
	v.bits |= (uint64_t)x << 1;
	return v;
}

static inline int32_t resolve_int32(value_t v)
{
	int32_t x = 0;
	x |= (int32_t)(v.bits >> 1);
	return x;
}

static inline bool is_varchar(value_t v)
{
	return v.bits & 1;
}
