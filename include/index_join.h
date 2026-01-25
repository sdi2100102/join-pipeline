#pragma once
#include <plan.h>
#include "table.h"  
#include "value.h" 
#include "index.h"

#include <iostream>
#include "hash/CuckooHash.hpp"
#include <cstring>
#include <bit>
#include <algorithm>
#include <unordered_map> 
#include <inner_column.h>

#include "unchained.h"

#include <nmmintrin.h> // compile with -msse4.2 flag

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

static void column_values_at_page(
	const IndexColumn& col,
	size_t page_idx,
	const std::vector<size_t>& row_indices,
	std::vector<value_t>& out_values,
	std::vector<uint16_t>& rank_table  // reusable buffer
) {
	const auto* page = col.pages[page_idx]->data;
	const uint16_t page_num_rows = *reinterpret_cast<const uint16_t*>(page);
	const value_t* data_begin = reinterpret_cast<const value_t*>(page + 4);
	const uint8_t* bitmap = reinterpret_cast<const uint8_t*>(page + PAGE_SIZE - (page_num_rows + 7) / 8);

	size_t required_size = (page_num_rows + 7) / 8;
	rank_table.resize(required_size);
	uint16_t cumulative = 0;
	for (size_t i = 0; i < rank_table.size(); ++i) {
		rank_table[i] = cumulative;
		cumulative += __builtin_popcount(bitmap[i]);
	}

	out_values.resize(row_indices.size());
	for (size_t i = 0; i < row_indices.size(); ++i) {
		size_t rid = row_indices[i];
		size_t byte_idx = rid / 8;
		size_t bit_idx = rid % 8;

		bool is_set = (bitmap[byte_idx] & (1u << bit_idx)) != 0;
		if (!is_set) {
			out_values[i] = VALNAN;
		}
		else {
			uint8_t mask = static_cast<uint8_t>((1u << bit_idx) - 1u);
			uint16_t rank_in_byte = __builtin_popcount(bitmap[byte_idx] & mask);
			uint16_t data_idx = rank_table[byte_idx] + rank_in_byte;
			out_values[i] = data_begin[data_idx];
		}
	}
}

struct BatchEmitter {
	ColumnarIndex* results{ nullptr };
	const Attributes* output_attrs{ nullptr };
	const ColumnarIndex* left{ nullptr };
	const ColumnarIndex* right{ nullptr };
	size_t page_capacity{ 0 };

	struct RowId { size_t left_row; size_t right_row; };
	std::vector<RowId> buffer;

	// Persistent reusable buffers
	std::vector<std::vector<size_t>> per_page_rows_cache;
	std::vector<std::vector<size_t>> per_page_targets_cache;
	std::vector<value_t> out_values_cache;
	std::vector<value_t> page_vals_cache;
	std::vector<uint16_t> rank_table_cache;

	BatchEmitter(ColumnarIndex& res, const Attributes& attrs)
		: results(&res), output_attrs(&attrs) {
		page_capacity = (PAGE_SIZE - 4 - 128) / sizeof(value_t);
		buffer.reserve(page_capacity);
	}

	void reset(ColumnarIndex& res, const Attributes& attrs) {
		results = &res;
		output_attrs = &attrs;
		page_capacity = (PAGE_SIZE - 4 - 128) / sizeof(value_t);
		buffer.clear();
	}

	void set_sources(const ColumnarIndex& l, const ColumnarIndex& r) {
		left = &l;
		right = &r;
	}

	void push(RowId rid) {
		buffer.push_back(rid);
		if (buffer.size() >= page_capacity) flush();
	}

	void flush() {
		if (!results || !output_attrs || !left || !right || buffer.empty()) return;

		for (size_t attr_idx = 0; attr_idx < output_attrs->size(); ++attr_idx) {
			auto [col_idx, type] = (*output_attrs)[attr_idx];
			bool from_left = col_idx < left->columns.size();
			const IndexColumn& src_col = from_left ? left->columns[col_idx]
				: right->columns[col_idx - left->columns.size()];

			auto& result_col = results->columns[attr_idx];
			IndexPage* page = result_col.new_page();
			uint8_t* page_data = reinterpret_cast<uint8_t*>(page->data);

			uint16_t num_rows = static_cast<uint16_t>(buffer.size());
			uint16_t num_non_null = 0;
			*reinterpret_cast<uint16_t*>(page_data) = num_rows;
			*reinterpret_cast<uint16_t*>(page_data + 2) = 0;

			value_t* data_begin = reinterpret_cast<value_t*>(page_data + 4);
			uint8_t* bitmap_begin = reinterpret_cast<uint8_t*>(page_data + PAGE_SIZE - (num_rows + 7) / 8);
			std::memset(bitmap_begin, 0, (num_rows + 7) / 8);

			std::vector<size_t> page_offsets;
			page_offsets.reserve(src_col.pages.size());
			size_t running = 0;
			for (size_t p = 0; p < src_col.pages.size(); ++p) {
				page_offsets.push_back(running);
				running += *reinterpret_cast<const uint16_t*>(src_col.pages[p]->data);
			}

			if (per_page_rows_cache.size() != src_col.pages.size()) {
				per_page_rows_cache.resize(src_col.pages.size());
				per_page_targets_cache.resize(src_col.pages.size());
			}
			for (auto& v : per_page_rows_cache) v.clear();
			for (auto& v : per_page_targets_cache) v.clear();

			out_values_cache.resize(buffer.size());
			std::fill(out_values_cache.begin(), out_values_cache.end(), VALNAN);
			page_vals_cache.clear();

			for (size_t i = 0; i < buffer.size(); ++i) {
				size_t abs_row = from_left ? buffer[i].left_row : buffer[i].right_row;

				auto it = std::upper_bound(page_offsets.begin(), page_offsets.end(), abs_row);
				if (it == page_offsets.begin()) continue;

				size_t page_idx = static_cast<size_t>(it - page_offsets.begin() - 1);
				if (page_idx >= src_col.pages.size()) continue;

				size_t row_in_page = abs_row - page_offsets[page_idx];
				uint16_t page_num_rows = *reinterpret_cast<const uint16_t*>(src_col.pages[page_idx]->data);
				if (row_in_page >= page_num_rows) continue;

				per_page_rows_cache[page_idx].push_back(row_in_page);
				per_page_targets_cache[page_idx].push_back(i);
			}

			for (size_t p = 0; p < per_page_rows_cache.size(); ++p) {
				if (per_page_rows_cache[p].empty()) continue;
				column_values_at_page(src_col, p, per_page_rows_cache[p], page_vals_cache, rank_table_cache);
				for (size_t j = 0; j < page_vals_cache.size(); ++j) {
					out_values_cache[per_page_targets_cache[p][j]] = page_vals_cache[j];
				}
			}

			for (size_t i = 0; i < out_values_cache.size(); ++i) {
				value_t val = out_values_cache[i];
				if (val != VALNAN) {
					bitmap_begin[i / 8] |= static_cast<uint8_t>(1u << (i % 8));
					data_begin[num_non_null++] = val;
				}
			}
			*reinterpret_cast<uint16_t*>(page_data + 2) = num_non_null;
		}
		results->num_rows += buffer.size();
		buffer.clear();
	}

	~BatchEmitter() { flush(); }
};

// Thread-local state and visitor used during probing with Unchained_Hashtable
static thread_local std::vector<BatchEmitter::RowId>* tls_matches = nullptr;
static thread_local size_t tls_probe_row = 0;
static thread_local bool tls_build_left = true;
static void visit_match(size_t build_row_id) {
	if (!tls_matches) return;
	if (tls_build_left)
		tls_matches->push_back({ build_row_id, tls_probe_row });
	else
		tls_matches->push_back({ tls_probe_row, build_row_id });
}

// tuple_t is provided by unchained.h

struct IndexJoin {

	static constexpr int build_threads = 16;
	static constexpr int post_process_threads = 16;
	static constexpr int probe_threads = 16;

	bool build_left;
	const ColumnarIndex& left;
	const ColumnarIndex& right;
	ColumnarIndex& results;
	size_t left_col, right_col;
	const Attributes& output_attrs;

	auto run_parallel() {
		for (auto [col_idx, type] : output_attrs)
			results.columns.emplace_back(type);
		results.num_rows = 0;

		const ColumnarIndex& build_index = build_left ? left : right;
		const ColumnarIndex& probe_index = build_left ? right : left;
		size_t build_col = build_left ? left_col : right_col;
		size_t probe_col = build_left ? right_col : left_col;

		/* Build phase using Unchained_Hashtable */
		const IndexColumn& build_column = build_index.columns[build_col];
		size_t num_build_pages = build_column.pages.size();

		// Calculate cumulative row counts for each page
		std::vector<size_t> build_page_row_offsets(num_build_pages + 1, 0);
		for (size_t p = 0; p < num_build_pages; ++p) {
			auto* page = build_column.pages[p]->data;
			auto page_num_rows = *reinterpret_cast<uint16_t*>(page);
			build_page_row_offsets[p + 1] = build_page_row_offsets[p] + page_num_rows;
		}

		size_t estimated_build_rows = build_page_row_offsets[num_build_pages];
		int dir_partitions = 16;
		if (estimated_build_rows > 10000) dir_partitions = 4096;
		else if (estimated_build_rows > 1000) dir_partitions = 1024;
		else if (estimated_build_rows > 100) dir_partitions = 256;
		Unchained_Hashtable ht(build_threads, post_process_threads, dir_partitions);
		std::vector<std::unique_ptr<consume_module>> consumers;
		consumers.reserve(build_threads);
		for (int r = 0; r < build_threads; ++r) consumers.emplace_back(std::make_unique<consume_module>(ht, r));

		auto build_task = [&](size_t begin, size_t end, size_t thread_rank) {
			for (size_t page_idx = begin; page_idx < end; ++page_idx) {
				auto* page = build_column.pages[page_idx]->data;
				auto page_num_rows = *reinterpret_cast<uint16_t*>(page);
				auto* data_begin = reinterpret_cast<value_t*>(page + 4);
				auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (page_num_rows + 7) / 8);
				
				size_t row_base = build_page_row_offsets[page_idx];
				uint16_t data_idx = 0;
				
				for (uint16_t i = 0; i < page_num_rows; ++i) {
					if (get_bitmap(bitmap, i)) {
						auto ref = data_begin[data_idx++];
						if (is_varchar(ref))
							throw std::runtime_error("Illegal join on VARCHAR column");
						auto key = resolve_int32(ref);
						uint64_t h = hash32(key, 0);
						tuple_t tup{ key, h, row_base + i };
						consumers[thread_rank]->consume(tup);
					}
				}
			}
		};

		FilterThreadPool build_pool(build_threads);
		build_pool.run(build_task, num_build_pages);

		// Aggregate consumed tuples and finalize hashtable
		for (int r = 0; r < build_threads; ++r) {
			consumers[r]->close();
		}
		ht.end_collection();

		/* Probe phase using hashtable lookup + visitor */
		const IndexColumn& probe_column = probe_index.columns[probe_col];
		size_t num_pages = probe_column.pages.size();

		// Calculate cumulative row counts for each page
		std::vector<size_t> page_row_offsets(num_pages + 1, 0);
		for (size_t p = 0; p < num_pages; ++p) {
			auto* page = probe_column.pages[p]->data;
			auto page_num_rows = *reinterpret_cast<uint16_t*>(page);
			page_row_offsets[p + 1] = page_row_offsets[p] + page_num_rows;
		}

		// Thread-local matches
		std::vector<std::vector<BatchEmitter::RowId>> thread_matches(num_pages);

		auto task = [&](size_t begin, size_t end, size_t) {
			for (size_t page_idx = begin; page_idx < end; ++page_idx) {
				auto* page = probe_column.pages[page_idx]->data;
				auto page_num_rows = *reinterpret_cast<uint16_t*>(page);
				auto* data_begin = reinterpret_cast<value_t*>(page + 4);
				auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (page_num_rows + 7) / 8);
				
				size_t probe_row_base = page_row_offsets[page_idx];
				uint16_t data_idx = 0;
				
				for (uint16_t i = 0; i < page_num_rows; ++i) {
					if (get_bitmap(bitmap, i)) {
						auto ref = data_begin[data_idx++];
						if (is_varchar(ref))
							throw std::runtime_error("Illegal join on VARCHAR column");
						auto value = resolve_int32(ref);
						// Set thread-local visitor context and perform lookup
						tls_matches = &thread_matches[page_idx];
						tls_probe_row = probe_row_base + i;
						tls_build_left = build_left;
						ht.lookup(value, visit_match);
					}
				}
			}
		};

		FilterThreadPool probe_pool(probe_threads); 
		probe_pool.run(task, num_pages);

		/* Result aggregation using batch emitter */
		BatchEmitter emitter(results, output_attrs);
		emitter.set_sources(left, right);

		for (const auto& page_matches : thread_matches) {
			for (const auto& row_id : page_matches) {
				emitter.push(row_id);
			}
		}
		emitter.flush();
	}

	auto run() {
		for (auto [col_idx, type] : output_attrs)
			results.columns.emplace_back(type);
		results.num_rows = 0;

		const ColumnarIndex& build_index = build_left ? left : right;
		const ColumnarIndex& probe_index = build_left ? right : left;
		size_t build_col = build_left ? left_col : right_col;
		size_t probe_col = build_left ? right_col : left_col;

		BatchEmitter emitter(results, output_attrs);
		emitter.set_sources(left, right);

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
						auto vec = std::vector<size_t>();
						vec.reserve(8);
						vec.push_back(row_idx);
						hash_table.emplace(value, std::move(vec));
					}
					else {
						itr.second->push_back(row_idx);
					}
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
								emitter.push({ build_row_idx, probe_row_idx });
							else
								emitter.push({ probe_row_idx, build_row_idx });
						}
					}
				}
				probe_row_idx++;
			}
		}
		emitter.flush();

	}
};