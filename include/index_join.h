#pragma once
#include <plan.h>
#include "table.h"  
#include "value.h" 
#include "index.h"

#include <iostream>
#include "hash/STLHash.hpp" // TODO: change to mapping

#define DEBUG false

using Attributes = std::vector<std::tuple<size_t, DataType>>;
using Record = std::vector<value_t>;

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

	void emplace_match(size_t left_row, size_t right_row) {
		for (size_t attr_idx = 0; attr_idx < output_attrs.size(); ++attr_idx) {
			auto [col_idx, type] = output_attrs[attr_idx];

			const IndexColumn& column = col_idx < left.columns.size()
				? left.columns[col_idx]
				: right.columns[col_idx - left.columns.size()];

			/* Find matching value */
			size_t current_row_idx = col_idx < left.columns.size() ? left_row : right_row;
			value_t value;
			bool found = false;
			namespace views = ranges::views;
			for (auto* page : column.pages | views::transform([](auto* page) { return page->data; })) {
				if (found) break;
				auto  page_num_rows = *reinterpret_cast<uint16_t*>(page);
				if (current_row_idx < page_num_rows) {
					auto* data_begin = reinterpret_cast<value_t*>(page + 4);
					auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (page_num_rows + 7) / 8);
					size_t data_idx = 0;
					for (uint16_t i = 0; i < page_num_rows; ++i) {
						if (get_bitmap(bitmap, i)) {
							if (i == current_row_idx) {
								value = data_begin[data_idx];
								found = true;
								break;
							}
							data_idx++;
						}
						else {
							if (i == current_row_idx) {
								value = VALNAN;
								found = true;
								break;
							}
						}
					}
				}
				else {
					current_row_idx -= page_num_rows;
				}
			}

			/* Insert match to results */
			auto& result_column = results.columns[attr_idx];
			std::byte* page;
			uint16_t num_rows;
			uint16_t num_non_null;

			if (result_column.pages.empty()) {
				page = result_column.new_page()->data;
				num_rows = 0;
				num_non_null = 0;
			}
			else {
				page = result_column.pages.back()->data;
				num_rows = *reinterpret_cast<uint16_t*>(page);
				num_non_null = *reinterpret_cast<uint16_t*>(page + 2);
			}

			if (4 + (num_non_null + 1) * 8 + ((num_rows + 1) / 8 + 1) > PAGE_SIZE) {
				page = result_column.new_page()->data;
				num_rows = 0;
				num_non_null = 0;
			}

			value_t* data_begin = reinterpret_cast<value_t*>(page + 4);
			uint8_t* bitmap_begin = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
			std::vector<uint8_t> bitmap;
			for (uint16_t i = 0; i < num_rows; ++i) {
				if (get_bitmap(bitmap_begin, i)) {
					set_bitmap(bitmap, i);
				}
				else {
					unset_bitmap(bitmap, i);
				}
			}

			if (DEBUG) std::cout << "col_idx=" << col_idx << " num_rows=" << num_rows
				<< " num_non_null=" << num_non_null << " bitmap=[";

			if (value != VALNAN) {
				set_bitmap(bitmap, num_rows);
				data_begin[num_non_null++] = value;
			}
			else {
				unset_bitmap(bitmap, num_rows);
			}
			num_rows++;

			if (DEBUG)
				for (uint16_t i = 0; i < bitmap.size(); ++i) {
					std::cout << std::bitset<8>(bitmap[i]);
				}
			if (DEBUG) std::cout << "] value=" << resolve_int32(value) << std::endl;

			*reinterpret_cast<uint16_t*>(page) = num_rows;
			*reinterpret_cast<uint16_t*>(page + 2) = static_cast<uint16_t>(num_non_null);
			memcpy(page + PAGE_SIZE - bitmap.size(), bitmap.data(), bitmap.size());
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
		std::vector<int32_t> placed_values; // TODO: remove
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
						placed_values.push_back(value);
					}
					else
						itr.second->push_back(row_idx);
				}
				row_idx++;
			}
		}

		if (DEBUG) for (auto value : placed_values) {
			auto pair = hash_table.find(value);
			auto rows = *pair.second;
			std::cout << "Hash | Value: " << value << " Rows:";
			for (auto row_idx : rows) {
				std::cout << " " << row_idx;
			}
			std::cout << std::endl;
		}

		const IndexColumn& probe_column = probe_index.columns[probe_col];
		size_t probe_row_idx = 0;
		namespace views = ranges::views;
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
						auto matched_rows = *pair.second;
						for (auto build_row_idx : matched_rows) {
							if (DEBUG) std::cout << "Match: build_row=" << build_row_idx << " probe_row=" << probe_row_idx << std::endl;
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