#pragma once
#include <plan.h>
#include "table.h"  
#include "value.h" 
#include "index.h"

#include <iostream>
#include "hash/CuckooHash.hpp" // TODO: change to mapping
#include <cstring>
#include <bit>

#define DEBUG false

static bool get_bitmap(const uint8_t* bitmap, uint16_t idx) {
	auto byte_idx = idx / 8;
	auto bit = idx % 8;
	return bitmap[byte_idx] & (1u << bit);
}

static void set_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
	while (bitmap.size() < idx / 8 + 1) {
		bitmap.emplace_back(0);
	}
	auto byte_idx = idx / 8;
	auto bit = idx % 8;
	bitmap[byte_idx] |= (1u << bit);
}

static void unset_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
	while (bitmap.size() < idx / 8 + 1) {
		bitmap.emplace_back(0);
	}
	auto byte_idx = idx / 8;
	auto bit = idx % 8;
	bitmap[byte_idx] &= ~(1u << bit);
}

struct IndexJoin {
	bool build_left;
	const ColumnarIndex& left;
	const ColumnarIndex& right;
	ColumnarIndex& results;
	size_t left_col, right_col;
	const Attributes& output_attrs;

	static inline value_t column_value_at(const IndexColumn& col, size_t row_idx) {
		for (auto* page : col.pages | ranges::views::transform([](auto* p) { return p->data; })) {
			auto page_rows = *reinterpret_cast<const uint16_t*>(page);
			if (row_idx >= page_rows) { row_idx -= page_rows; continue; }

			auto* data_begin = reinterpret_cast<const value_t*>(page + 4);
			auto* bitmap     = reinterpret_cast<const uint8_t*>(page + PAGE_SIZE - (page_rows + 7) / 8);

			size_t full_bytes = row_idx / 8;
			uint8_t mask      = (1u << (row_idx % 8)) - 1u;

			size_t data_idx = 0;
			for (size_t b = 0; b < full_bytes; ++b) data_idx += __builtin_popcount(bitmap[b]);
			data_idx += __builtin_popcount(static_cast<uint8_t>(bitmap[full_bytes] & mask));

			bool is_null = (bitmap[full_bytes] & (1u << (row_idx % 8))) == 0;
			return is_null ? VALNAN : data_begin[data_idx];
		}
		return VALNAN;
	}

	void emplace_match(size_t left_row, size_t right_row) {
        for (size_t attr_idx = 0; attr_idx < output_attrs.size(); ++attr_idx) {
            auto [col_idx, type] = output_attrs[attr_idx];
            bool from_left = col_idx < left.columns.size();
            const IndexColumn& src_col = from_left
                ? left.columns[col_idx]
                : right.columns[col_idx - left.columns.size()];
            size_t src_row = from_left ? left_row : right_row;
            value_t value = column_value_at(src_col, src_row);

            auto& result_column = results.columns[attr_idx];
            std::byte* page;
            uint16_t num_rows;
            uint16_t num_non_null;

            if (result_column.pages.empty()) {
                page = result_column.new_page()->data;
                num_rows = 0;
                num_non_null = 0;
            } else {
                page = result_column.pages.back()->data;
                num_rows = *reinterpret_cast<uint16_t*>(page);
                num_non_null = *reinterpret_cast<uint16_t*>(page + 2);
            }

            if (4 + (num_non_null + 1) * sizeof(value_t) + ((num_rows + 1 + 7) / 8) > PAGE_SIZE) {
                page = result_column.new_page()->data;
                num_rows = 0;
                num_non_null = 0;
            }

            value_t* data_begin = reinterpret_cast<value_t*>(page + 4);

            const uint16_t old_bitmap_bytes = static_cast<uint16_t>((num_rows + 7) / 8);
            const uint16_t new_bitmap_bytes = static_cast<uint16_t>(((num_rows + 1) + 7) / 8);
            uint8_t* old_bitmap_begin = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - old_bitmap_bytes);
            uint8_t* new_bitmap_begin = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - new_bitmap_bytes);

            // If bitmap grows (every 8 rows), shift existing bytes once and clear the new byte.
            if (new_bitmap_bytes > old_bitmap_bytes) {
                std::memmove(new_bitmap_begin, old_bitmap_begin, old_bitmap_bytes);
                new_bitmap_begin[old_bitmap_bytes] = 0;
            }

            uint8_t* bitmap_begin = new_bitmap_begin;
            uint16_t bit_idx = num_rows; // new row index

            if (value != VALNAN) {
                bitmap_begin[bit_idx / 8] |= static_cast<uint8_t>(1u << (bit_idx % 8));
                data_begin[num_non_null++] = value;
            } else {
                bitmap_begin[bit_idx / 8] &= static_cast<uint8_t>(~(1u << (bit_idx % 8)));
            }
            num_rows++;

            *reinterpret_cast<uint16_t*>(page) = num_rows;
            *reinterpret_cast<uint16_t*>(page + 2) = static_cast<uint16_t>(num_non_null);
        }
        results.num_rows++;
    }

	// TODO: move to source file
	auto run() {
		for (auto [col_idx, type] : output_attrs)
			results.columns.emplace_back(type);
		results.num_rows = 0;

		const ColumnarIndex& build_index = build_left ? left : right;
		const ColumnarIndex& probe_index = build_left ? right : left;
		size_t build_col = build_left ? left_col : right_col;
		size_t probe_col = build_left ? right_col : left_col;

		MyHash<int32_t, std::vector<size_t>> hash_table;
		const IndexColumn& build_column = build_index.columns[build_col];
		size_t row_idx = 0;
		namespace views = ranges::views;
		for (auto* page : build_column.pages | views::transform([](auto* page) { return page->data; })) {
			auto  page_num_rows = *reinterpret_cast<uint16_t*>(page);
			auto* data_begin = reinterpret_cast<value_t*>(page + 4);
			auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (page_num_rows + 7) / 8);
			uint16_t data_idx = 0;
			for (uint16_t i = 0; i < page_num_rows; ++i) {
				if (get_bitmap(bitmap, i)) {
					auto ref = data_begin[data_idx++];
					if (is_varchar(ref))
						throw std::runtime_error("Illegal join on VARCHAR column");
					auto value = resolve_int32(ref);
					if (auto itr = hash_table.find(value); itr == hash_table.end()) {
						hash_table.emplace(value, std::vector<size_t>(1, row_idx));
					} else
						itr.second->push_back(row_idx);
				}
				row_idx++;
			}
		}

		const IndexColumn& probe_column = probe_index.columns[probe_col];
		size_t probe_row_idx = 0;
		for (auto* page : probe_column.pages | views::transform([](auto* page) { return page->data; })) {
			auto  page_num_rows = *reinterpret_cast<uint16_t*>(page);
			auto* data_begin = reinterpret_cast<value_t*>(page + 4);
			auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (page_num_rows + 7) / 8);
			uint16_t data_idx = 0;
			for (uint16_t i = 0; i < page_num_rows; ++i) {
				if (get_bitmap(bitmap, i)) {
					auto ref = data_begin[data_idx++];
					if (is_varchar(ref))
						throw std::runtime_error("Illegal join on VARCHAR column");
					auto value = resolve_int32(ref);
					if (auto pair = hash_table.find(value); pair != hash_table.end()) {
						const auto& matched_rows = *pair.second;
						for (auto build_row_idx : matched_rows) {
                            if (build_left)
                                emplace_match(build_row_idx, probe_row_idx);
                            else
                                emplace_match(probe_row_idx, build_row_idx);
                        }
                    }
				}
				probe_row_idx++;
			}
		}
	}
};