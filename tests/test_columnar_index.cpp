#include <catch2/catch_test_macros.hpp>
#include "attribute.h"
#include "table.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string.h>
#include <string>
#include <variant>
#include <vector>
#include <string>
#include <charconv>
#include <common.h>
#include <csv_parser.h>
#include <inner_column.h>
#include <plan.h>
#include "index.h"
#include "value.h"
#include <optional>

#define DEBUG false

std::vector<struct Attribute> infer_attributes_from_csv(const std::string& csv_path) {
	std::ifstream file(csv_path);
	if (!file.is_open())
		throw std::runtime_error("Could not open CSV file: " + csv_path);
	std::string header_line;
	std::getline(file, header_line);
	std::vector<std::string> column_names;
	std::istringstream header_stream(header_line);
	std::string column_name;
	while (std::getline(header_stream, column_name, ','))
		column_names.push_back(column_name);
	std::vector<DataType> inferred_types(column_names.size(), DataType::INT32);
	std::string data_line;
	int sample_rows = 0;
	while (std::getline(file, data_line) && sample_rows < 10) {
		std::istringstream data_stream(data_line);
		std::string value;
		size_t col_idx = 0;
		while (std::getline(data_stream, value, ',') && col_idx < column_names.size()) {
			if (inferred_types[col_idx] == DataType::VARCHAR) {
				col_idx++;
				continue;
			}
			// Skip empty/null values
			if (value.empty()) {
				col_idx++;
				continue;
			}
			int32_t int_val;
			auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), int_val);
			if (ec != std::errc() || ptr != value.data() + value.size())
				inferred_types[col_idx] = DataType::VARCHAR;
			col_idx++;
		}
		sample_rows++;
	}
	std::vector<struct Attribute> attributes;
	for (size_t i = 0; i < column_names.size(); i++)
		attributes.push_back({ inferred_types[i], column_names[i] });
	return attributes;
}

static bool idx_get_bitmap(const uint8_t* bitmap, uint16_t idx) {
	auto byte_idx = idx / 8;
	auto bit      = idx % 8;
	return bitmap[byte_idx] & (1u << bit);
}

static void dump_index(const ColumnarIndex& index) {
	std::vector<std::vector<std::optional<value_t>>> cols;
	cols.reserve(index.columns.size());
	for (auto& column : index.columns) {
		std::vector<std::optional<value_t>> values(index.num_rows);
		size_t                              row_idx = 0;
		for (auto* page_ptr : column.pages) {
			auto* page     = page_ptr->data;
			auto  num_rows = *reinterpret_cast<const uint16_t*>(page);
			auto* data_begin =
				reinterpret_cast<const value_t*>(page + 4);
			auto* bitmap = reinterpret_cast<const uint8_t*>(
				page + INDEX_PAGE_SIZE - (num_rows + 7) / 8);
			uint16_t data_idx = 0;
			for (uint16_t i = 0; i < num_rows; ++i) {
				if (idx_get_bitmap(bitmap, i)) {
					values[row_idx] = data_begin[data_idx++];
				}
				++row_idx;
			}
		}
		cols.emplace_back(std::move(values));
	}
	std::cout << "Index dump (" << index.num_rows << " rows)\n";
	for (size_t r = 0; r < index.num_rows; ++r) {
		for (size_t c = 0; c < cols.size(); ++c) {
			if (c) std::cout << ',';
			if (cols[c][r].has_value()) {
				std::cout << resolve_int32(cols[c][r].value());
			} else {
				std::cout << "NULL";
			}
		}
		std::cout << '\n';
	}
}

static bool tables_match(const ColumnarTable& table, const ColumnarIndex& index) {
	// Check if row counts match
	if (table.num_rows != index.num_rows)
		return false;
	
	// Check if column counts match
	if (table.columns.size() != index.columns.size())
		return false;
	
	// Extract all values from table (raw int32 values)
	std::vector<std::vector<std::optional<int32_t>>> table_values;
	table_values.reserve(table.columns.size());
	
	for (auto& column : table.columns) {
		std::vector<std::optional<int32_t>> values(table.num_rows);
		size_t row_idx = 0;
		
		for (auto* page_ptr : column.pages) {
			auto* page = page_ptr->data;
			auto num_rows = *reinterpret_cast<const uint16_t*>(page);
			auto* data_begin = reinterpret_cast<const int32_t*>(page + 4);
			auto* bitmap = reinterpret_cast<const uint8_t*>(
				page + PAGE_SIZE - (num_rows + 7) / 8);
			
			uint16_t data_idx = 0;
			for (uint16_t i = 0; i < num_rows; ++i) {
				if (idx_get_bitmap(bitmap, i)) {
					values[row_idx] = data_begin[data_idx++];
				}
				++row_idx;
			}
		}
		table_values.emplace_back(std::move(values));
	}
	
	// Extract all values from index and resolve int32 values
	std::vector<std::vector<std::optional<int32_t>>> index_values;
	index_values.reserve(index.columns.size());
	
	for (auto& column : index.columns) {
		std::vector<std::optional<int32_t>> values(index.num_rows);
		size_t row_idx = 0;
		
		for (auto* page_ptr : column.pages) {
			auto* page = page_ptr->data;
			auto num_rows = *reinterpret_cast<const uint16_t*>(page);
			auto* data_begin = reinterpret_cast<const value_t*>(page + 4);
			auto* bitmap = reinterpret_cast<const uint8_t*>(
				page + INDEX_PAGE_SIZE - (num_rows + 7) / 8);
			
			uint16_t data_idx = 0;
			for (uint16_t i = 0; i < num_rows; ++i) {
				if (idx_get_bitmap(bitmap, i)) {
					values[row_idx] = resolve_int32(data_begin[data_idx++]);
				}
				++row_idx;
			}
		}
		index_values.emplace_back(std::move(values));
	}
	
	// Compare all values
	for (size_t col = 0; col < table_values.size(); ++col) {
		for (size_t row = 0; row < table.num_rows; ++row) {
			const auto& table_val = table_values[col][row];
			const auto& index_val = index_values[col][row];
			
			// Both NULL
			if (!table_val.has_value() && !index_val.has_value())
				continue;
			
			// One NULL, one not
			if (table_val.has_value() != index_val.has_value())
				return false;
			
			// Both have values - compare them
			if (table_val.value() != index_val.value())
				return false;
		}
	}
	
	return true;
}

TEST_CASE("Test conversion from columnar") {
	const std::string csv_path = "tests/test_set_large_int.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	ColumnarTable table = Table::from_csv(attributes, csv_path, NULL);
	ColumnarIndex index = ColumnarIndex::from_columnar(table);

	if (DEBUG) {
		std::cout << "Dump Table\n";
		Table row_table = Table::from_columnar(table);
		row_table.print(row_table.table());
		dump_index(index);
	}
	
	REQUIRE(tables_match(table, index));
}

TEST_CASE("Test reference emplacement") {
	ColumnarIndex index;
	std::vector<value_t> ref_vector;

	std::vector<int32_t> col1 = { 1,2,3 };
	for (auto& x : col1) {
		value_t v = make_int32(x);
		ref_vector.push_back(v);
	}
	index.columns.emplace_back(DataType::INT32);
	emplace_ref_vector(index,ref_vector,0);
	ref_vector.clear();

	index.columns.emplace_back(DataType::INT32);

	std::vector<int32_t> col2 = { 4,5,6 };
	for (auto& x : col2) {
		value_t v = make_int32(x);
		ref_vector.push_back(v);
	}
	index.columns.emplace_back(DataType::INT32);
	emplace_ref_vector(index,ref_vector,2);
	ref_vector.clear();

	index.columns.emplace_back(DataType::INT32);

	if (DEBUG) {
		dump_index(index);
	}
}