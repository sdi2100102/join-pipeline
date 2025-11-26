#pragma once

#include <stdint.h>

typedef struct {
    uint64_t bits;
} value_t;

/* varchar reference layout:
   bit  0      : is_string (1)
   bits 1..6   : column_idx (6)
   bits 7..34  : page_idx (28)
   bits 35..47 : page_offset (13)
   bits 48..63 : string_size (16)
*/

static inline value_t make_string_ref(
    uint8_t column_idx,
    uint32_t page_idx,
    uint16_t page_offset,
    uint16_t string_size
){
    value_t v = {0};
    v.bits |= (uint64_t)1; // is_string
    v.bits |= (uint64_t)column_idx  << 1;
    v.bits |= (uint64_t)page_idx     << 7;
    v.bits |= (uint64_t)page_offset  << 35;
    v.bits |= (uint64_t)string_size  << 48;
    return v;
}

/* int32 layout:
   bit 0       : is_string (0)
   bits 1..32  : int32 value
*/
static inline value_t make_int32(int32_t x) {
    value_t v = {0};
    v.bits |= (uint64_t)x << 1;
    return v;
}

static inline int32_t resolve_int32(value_t v) {
	int32_t x = 0; 
	x |= (int32_t)(v.bits >> 1);
	return x;
}

static inline int is_string_ref(value_t v) {
    return v.bits & 1;
}
