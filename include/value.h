#pragma once

#include <stdint.h>

/* varchar reference layout:
	bits 57..64 : table_idx (8)
	bits 49..56 : column_idx (8)
	bits 17..48 : page_idx (32)
	bits 1..16  : offset_idx (15)
	bit 0       : is_string (1)
*/

/* int32 layout:
	bits 1..32  : int32 value
	bit 0       : is_string (0)
*/

typedef uint64_t value_t;

constexpr value_t VALNAN{0x8000000000000000ULL}; // lsb = 0 -> int32_t, msb = 1 -> invalid number
constexpr uint64_t max_offset_idx = 32767; // 2^15-1

typedef struct {
	uint8_t table_idx;
	uint8_t column_idx;
	uint32_t page_idx;
	uint16_t offset_idx;
}value_fields_t;

static inline value_t make_varchar(const value_fields_t& fields) {
	value_t v = { 0 };
	v |= (uint64_t)fields.table_idx << 56;
	v |= (uint64_t)fields.column_idx << 48;
	v |= (uint64_t)fields.page_idx << 16;
	v |= (uint64_t)fields.offset_idx << 1;
	v |= (uint64_t)1;
	return v;
}

static inline value_fields_t resolve_varchar(value_t v) {
	value_fields_t fields = { 0 };
	fields.table_idx = (uint8_t)((v >> 56) & 0xFF);
	fields.column_idx = (uint8_t)((v >> 48) & 0xFF);
	fields.page_idx = (uint32_t)((v >> 16) & 0xFFFFFFFF);
	fields.offset_idx = (uint16_t)((v >> 1) & 0x7FFF);
	return fields;
}

static inline value_t make_int32(int32_t x) {
	value_t v = { 0 };
	v |= (uint64_t)x << 1;
	return v;
}

static inline int32_t resolve_int32(value_t v) {
	int32_t x = 0;
	x |= (int32_t)(v >> 1);
	return x;
}

static inline bool is_varchar(value_t v) {
	return v & 1;
}