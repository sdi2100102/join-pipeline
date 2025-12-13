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
#include <optional>
#include "index.h"
#include "value.h"
#include "index_join.h"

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

// TODO: revert
// static bool get_bitmap(const uint8_t* bitmap, uint16_t idx) {
// 	auto byte_idx = idx / 8;
// 	auto bit = idx % 8;
// 	return bitmap[byte_idx] & (1u << bit);
// }

static void dump_index(const ColumnarIndex& index) {
	std::vector<std::vector<std::optional<value_t>>> cols;
	cols.reserve(index.columns.size());
	for (auto& column : index.columns) {
		std::vector<std::optional<value_t>> values(index.num_rows);
		size_t                              row_idx = 0;
		for (auto* page_ptr : column.pages) {
			auto* page = page_ptr->data;
			auto  num_rows = *reinterpret_cast<const uint16_t*>(page);
			auto* data_begin =
				reinterpret_cast<const value_t*>(page + 4);
			auto* bitmap = reinterpret_cast<const uint8_t*>(
				page + INDEX_PAGE_SIZE - (num_rows + 7) / 8);
			uint16_t data_idx = 0;
			for (uint16_t i = 0; i < num_rows; ++i) {
				if (get_bitmap(bitmap, i)) {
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
			}
			else {
				std::cout << "NULL";
			}
		}
		std::cout << '\n';
	}
}

static bool tables_match(const ColumnarTable& table, const ColumnarIndex& index, const std::vector<ColumnarTable>& inputs) {
	if (table.num_rows != index.num_rows) {
		std::cerr << "Row count mismatch: table=" << table.num_rows << " index=" << index.num_rows << '\n';
		return false;
	}

	if (table.columns.size() != index.columns.size()) {
		std::cerr << "Column count mismatch: table=" << table.columns.size() << " index=" << index.columns.size() << '\n';
		return false;
	}

	for (size_t col_idx = 0; col_idx < table.columns.size(); ++col_idx) {
		auto& table_column = table.columns[col_idx];
		auto& index_column = index.columns[col_idx];

		if (table_column.type != index_column.type) {
			std::cerr << "Type mismatch at column " << col_idx << '\n';
			return false;
		}

		// Extract values from table
		std::vector<std::optional<std::variant<int32_t, std::string>>> table_values(table.num_rows);
		size_t table_row_idx = 0;
		for (size_t page_iter = 0; page_iter < table_column.pages.size(); ++page_iter) {
			auto* page_ptr = table_column.pages[page_iter];
			auto* page = page_ptr->data;
			auto num_rows = *reinterpret_cast<const uint16_t*>(page);

			switch (table_column.type) {
			case DataType::INT32: {
				auto* data_begin = reinterpret_cast<const int32_t*>(page + 4);
				auto* bitmap = reinterpret_cast<const uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
				uint16_t data_idx = 0;
				for (uint16_t i = 0; i < num_rows; ++i) {
					if (get_bitmap(bitmap, i)) {
						table_values[table_row_idx++] = data_begin[data_idx++];
					}
					else {
						++table_row_idx;
					}
				}
				break;
			}
			case DataType::VARCHAR: {
				if (num_rows == 0xffff) {
					// Long string header page
					auto num_chars = *reinterpret_cast<const uint16_t*>(page + 2);
					auto* data_begin = reinterpret_cast<const char*>(page + 4);
					std::string value{ data_begin, data_begin + num_chars };

					// Collect continuation pages
					size_t next_page_idx = page_iter + 1;
					while (next_page_idx < table_column.pages.size()) {
						auto* next_page = table_column.pages[next_page_idx]->data;
						auto next_num_rows = *reinterpret_cast<const uint16_t*>(next_page);

						if (next_num_rows != 0xfffe) {
							break; // Not a continuation page
						}

						auto next_num_chars = *reinterpret_cast<const uint16_t*>(next_page + 2);
						auto* next_data_begin = reinterpret_cast<const char*>(next_page + 4);
						value.insert(value.end(), next_data_begin, next_data_begin + next_num_chars);

						page_iter = next_page_idx;
						next_page_idx++;
					}

					if (table_row_idx >= table.num_rows) {
						throw std::runtime_error("table_row_idx out of bounds");
					}
					table_values[table_row_idx++] = value;
				}
				else if (num_rows == 0xfffe) {
					// Continuation page without header - skip it
					continue;
				}
				else {
					auto num_non_null = *reinterpret_cast<const uint16_t*>(page + 2);
					auto* offset_begin = reinterpret_cast<const uint16_t*>(page + 4);
					auto* data_begin = reinterpret_cast<const char*>(page + 4 + num_non_null * 2);
					auto* string_begin = data_begin;
					auto* bitmap = reinterpret_cast<const uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
					uint16_t data_idx = 0;
					for (uint16_t i = 0; i < num_rows; ++i) {
						if (get_bitmap(bitmap, i)) {
							auto offset = offset_begin[data_idx++];
							std::string value{ string_begin, data_begin + offset };
							string_begin = data_begin + offset;
							table_values[table_row_idx++] = value;
						}
						else {
							++table_row_idx;
						}
					}
				}
				break;
			}
			default:
				throw std::runtime_error("Unsupported type in tables_match");
			}
		}

		// Extract values from index
		std::vector<std::optional<value_t>> index_values(index.num_rows);
		size_t index_row_idx = 0;
		for (auto* page_ptr : index_column.pages) {
			auto* page = page_ptr->data;
			auto num_rows = *reinterpret_cast<const uint16_t*>(page);
			auto* data_begin = reinterpret_cast<const value_t*>(page + 4);
			auto* bitmap = reinterpret_cast<const uint8_t*>(page + INDEX_PAGE_SIZE - (num_rows + 7) / 8);
			uint16_t data_idx = 0;
			for (uint16_t i = 0; i < num_rows; ++i) {
				if (get_bitmap(bitmap, i)) {
					index_values[index_row_idx++] = data_begin[data_idx++];
				}
				else {
					++index_row_idx;
				}
			}
		}

		// Compare values
		for (size_t row_idx = 0; row_idx < table.num_rows; ++row_idx) {
			if (!table_values[row_idx].has_value() && !index_values[row_idx].has_value()) {
				continue; // Both NULL
			}
			if (table_values[row_idx].has_value() != index_values[row_idx].has_value()) {
				std::cerr << "NULL mismatch at row=" << row_idx << " col=" << col_idx << '\n';
				return false;
			}

			if (table_column.type == DataType::INT32) {
				int32_t table_val = std::get<int32_t>(table_values[row_idx].value());
				int32_t index_val = resolve_int32(index_values[row_idx].value());
				if (table_val != index_val) {
					std::cerr << "INT32 mismatch at row=" << row_idx << " col=" << col_idx
						<< " table=" << table_val << " index=" << index_val << '\n';
					return false;
				}
			}
			else if (table_column.type == DataType::VARCHAR) {
				std::string table_val = std::get<std::string>(table_values[row_idx].value());
				std::string index_val = index.materialize_varchar(inputs, index_values[row_idx].value());
				if (table_val != index_val) {
					std::cerr << "VARCHAR mismatch at row=" << row_idx << " col=" << col_idx
						<< " table=\"" << table_val << "\" index=\"" << index_val << "\"\n";
					return false;
				}
			}
		}
	}

	return true;
}

static bool equal_columnar_tables(const ColumnarTable& table1,
	const ColumnarTable& table2) {
	if (table1.num_rows != table2.num_rows) {
		if (DEBUG) std::cout << "Row count mismatch: table1=" << table1.num_rows << " table2=" << table2.num_rows << '\n';
		return false;
	}
	if (DEBUG) std::cout << "Row count: " << table1.num_rows << '\n';

	if (table1.columns.size() != table2.columns.size()) {
		if (DEBUG) std::cout << "Column count mismatch: table1=" << table1.columns.size() << " table2=" << table2.columns.size() << '\n';
		return false;
	}
	if (DEBUG) std::cout << "Column count: " << table1.columns.size() << '\n';

	for (size_t col_idx = 0; col_idx < table1.columns.size(); col_idx++) {
		const Column& column1 = table1.columns[col_idx];
		const Column& column2 = table2.columns[col_idx];

		if (column1.type != column2.type) {
			if (DEBUG) std::cout << "Type mismatch at column " << col_idx << '\n';
			return false;
		}
		if (DEBUG) std::cout << "Column " << col_idx << " type matches\n";

		if (column1.pages.size() != column2.pages.size()) {
			if (DEBUG) std::cout << "Page count mismatch at column " << col_idx << ": table1=" << column1.pages.size() << " table2=" << column2.pages.size() << '\n';
			return false;
		}
		if (DEBUG) std::cout << "Column " << col_idx << " page count: " << column1.pages.size() << '\n';

		for (size_t page_idx = 0; page_idx < column1.pages.size(); page_idx++) {
			const uint8_t* data1 = reinterpret_cast<const uint8_t*>(column1.pages[page_idx]->data);
			const uint8_t* data2 = reinterpret_cast<const uint8_t*>(column2.pages[page_idx]->data);
			uint16_t num_rows1 = *reinterpret_cast<const uint16_t*>(column1.pages[page_idx]->data);
			uint16_t num_rows2 = *reinterpret_cast<const uint16_t*>(column2.pages[page_idx]->data);

			if (num_rows1 != num_rows2) {
				if (DEBUG) std::cout << "Row count mismatch at column " << col_idx << " page " << page_idx
					<< ": table1=" << num_rows1 << " table2=" << num_rows2 << '\n';
				return false;
			}

			size_t bitmap_size = (num_rows1 + 7) / 8;
			size_t page_size = (column1.type == DataType::VARCHAR) ? PAGE_SIZE : PAGE_SIZE;

			if (column1.type == DataType::INT32) {
				// Count non-null int32 values in each page
				uint16_t count1 = 0, count2 = 0;
				for (uint16_t i = 0; i < num_rows1; i++) {
					size_t bitmap_idx = page_size - bitmap_size + (i / 8);
					uint8_t bit = i % 8;
					if (data1[bitmap_idx] & (1u << bit)) count1++;
					if (data2[bitmap_idx] & (1u << bit)) count2++;
				}

				if (DEBUG) {
					std::cout << "Column " << col_idx << " page " << page_idx << ":\n";
					std::cout << "  Table1: " << num_rows1 << " rows, " << count1 << " non-null int32\n";
					std::cout << "  Table2: " << num_rows2 << " rows, " << count2 << " non-null int32\n";
				}

				// Compare header
				if (std::memcmp(data1, data2, 4) != 0) {
					if (DEBUG) std::cout << "Header mismatch at column " << col_idx << " page " << page_idx << '\n';
					return false;
				}

				// Compare data section
				size_t data_size = count1 * 4;
				if (std::memcmp(data1 + 4, data2 + 4, data_size) != 0) {
					if (DEBUG) std::cout << "Data section mismatch at column " << col_idx << " page " << page_idx << '\n';
					return false;
				}

				// Compare bitmap
				for (uint16_t i = 0; i < num_rows1; i++) {
					size_t bitmap_idx = page_size - bitmap_size + (i / 8);
					uint8_t bit = i % 8;
					bool bit1 = data1[bitmap_idx] & (1u << bit);
					bool bit2 = data2[bitmap_idx] & (1u << bit);
					if (bit1 != bit2) {
						if (DEBUG) std::cout << "Bitmap bit mismatch at column " << col_idx << " page " << page_idx
							<< " row " << i << '\n';
						return false;
					}
				}
			}
			else if (column1.type == DataType::VARCHAR) {
				// Handle long string pages (num_rows == 0xffff or 0xfffe)
				if (num_rows1 == 0xffff || num_rows1 == 0xfffe) {
					// For long string pages, compare the written data section
					auto num_chars1 = *reinterpret_cast<const uint16_t*>(data1 + 2);
					auto num_chars2 = *reinterpret_cast<const uint16_t*>(data2 + 2);

					if (num_chars1 != num_chars2) {
						if (DEBUG) std::cout << "Long string char count mismatch at column " << col_idx << " page " << page_idx << '\n';
						return false;
					}

					// Compare the actual string data
					if (std::memcmp(data1 + 4, data2 + 4, num_chars1) != 0) {
						if (DEBUG) std::cout << "Long string data mismatch at column " << col_idx << " page " << page_idx << '\n';
						return false;
					}
				}
				else {
					// Regular varchar page: compare data section before bitmap
					auto num_non_null1 = *reinterpret_cast<const uint16_t*>(data1 + 2);
					auto num_non_null2 = *reinterpret_cast<const uint16_t*>(data2 + 2);

					if (num_non_null1 != num_non_null2) {
						if (DEBUG) std::cout << "Non-null count mismatch at column " << col_idx << " page " << page_idx
							<< ": table1=" << num_non_null1 << " table2=" << num_non_null2 << '\n';
						return false;
					}

					// Compare header + offsets + string data
					size_t data_section_size = 4 + num_non_null1 * 2;
					auto* string_data1 = data1 + 4 + num_non_null1 * 2;
					auto* string_data2 = data2 + 4 + num_non_null1 * 2;

					if (std::memcmp(data1, data2, data_section_size) != 0) {
						if (DEBUG) std::cout << "Header/offset mismatch at column " << col_idx << " page " << page_idx << '\n';
						return false;
					}

					// Find actual string data length from offsets
					auto* offsets1 = reinterpret_cast<const uint16_t*>(data1 + 4);
					size_t actual_string_size = (num_non_null1 > 0) ? offsets1[num_non_null1 - 1] : 0;

					// Compare only the actual string data, not padding
					for (size_t i = 0; i < actual_string_size; i++) {
						if (string_data1[i] != string_data2[i]) {
							if (DEBUG) {
								std::cout << "String data mismatch at column " << col_idx << " page " << page_idx
									<< " offset " << i << ": table1='" << string_data1[i]
									<< "' (0x" << std::hex << (int)string_data1[i] << std::dec
									<< ") table2='" << string_data2[i]
									<< "' (0x" << std::hex << (int)string_data2[i] << std::dec << ")\n";
							}
							return false;
						}
					}

					// Check bitmap section's individual bits
					for (uint16_t i = 0; i < num_rows1; i++) {
						size_t bitmap_idx = page_size - bitmap_size + (i / 8);
						uint8_t bit = i % 8;
						bool bit1 = data1[bitmap_idx] & (1u << bit);
						bool bit2 = data2[bitmap_idx] & (1u << bit);
						if (bit1 != bit2) {
							if (DEBUG) std::cout << "Bitmap bit mismatch at column " << col_idx << " page " << page_idx
								<< " row " << i << '\n';
							return false;
						}
					}
				}
			}

			if (DEBUG) std::cout << "Column " << col_idx << " page " << page_idx << " data matches\n";
		}
	}
	if (DEBUG) std::cout << "All fields match\n";
	return true;
}

TEST_CASE("Test conversion from columnar (int32)") {
	const std::string csv_path = "tests/test_sets/int.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& table = inputs[0];
	ColumnarIndex index = ColumnarIndex::from_columnar(table);
	ColumnarTable reverted_table = index.to_columnar(inputs);

	if (DEBUG) {
		std::cout << "Dump Original Table\n";
		Table row_table = Table::from_columnar(table);
		row_table.print(row_table.table());
		dump_index(index);
		std::cout << "Dump Reverted Table\n";
		Table reverted_row_table = Table::from_columnar(reverted_table);
		reverted_row_table.print(reverted_row_table.table());
	}

	REQUIRE(tables_match(table, index, inputs));
	REQUIRE(equal_columnar_tables(table, reverted_table));
}

TEST_CASE("Test conversion from columnar (varchar)") {
	const std::string csv_path = "tests/test_sets/varchar.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& table = inputs[0];
	ColumnarIndex index = ColumnarIndex::from_columnar(table);
	ColumnarTable reverted_table = index.to_columnar(inputs);

	if (DEBUG) {
		std::cout << "Dump Original Table\n";
		Table row_table = Table::from_columnar(table);
		row_table.print(row_table.table());
		dump_index(index);
		std::cout << "Dump Reverted Table\n";
		Table reverted_row_table = Table::from_columnar(reverted_table);
		reverted_row_table.print(reverted_row_table.table());
	}

	REQUIRE(tables_match(table, index, inputs));
	REQUIRE(equal_columnar_tables(table, reverted_table));
}

TEST_CASE("Test conversion from columnar (max string length)") {
	const std::string csv_path = "tests/test_sets/max_string.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& table = inputs[0];
	ColumnarIndex index = ColumnarIndex::from_columnar(table);
	ColumnarTable reverted_table = index.to_columnar(inputs);

	if (DEBUG) {
		std::cout << "Dump Original Table\n";
		Table row_table = Table::from_columnar(table);
		row_table.print(row_table.table());
		dump_index(index);
		std::cout << "Dump Reverted Table\n";
		Table reverted_row_table = Table::from_columnar(reverted_table);
		reverted_row_table.print(reverted_row_table.table());
	}

	REQUIRE(tables_match(table, index, inputs));
	REQUIRE(equal_columnar_tables(table, reverted_table));
}

TEST_CASE("Test conversion from columnar (long strings)") {
	const std::string csv_path = "tests/test_sets/long_strings.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& table = inputs[0];
	ColumnarIndex index = ColumnarIndex::from_columnar(table);
	ColumnarTable reverted_table = index.to_columnar(inputs);

	if (DEBUG) {
		std::cout << "Dump Original Table\n";
		Table row_table = Table::from_columnar(table);
		row_table.print(row_table.table());
		dump_index(index);
		std::cout << "Dump Reverted Table\n";
		Table reverted_row_table = Table::from_columnar(reverted_table);
		reverted_row_table.print(reverted_row_table.table());
	}

	REQUIRE(tables_match(table, index, inputs));
	REQUIRE(equal_columnar_tables(table, reverted_table));
}

TEST_CASE("Test conversion from columnar (multi page long strings)") {
	const std::string csv_path = "tests/test_sets/multi_page_long_strings.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& table = inputs[0];
	ColumnarIndex index = ColumnarIndex::from_columnar(table);
	ColumnarTable reverted_table = index.to_columnar(inputs);

	if (DEBUG) {
		std::cout << "Dump Original Table\n";
		Table row_table = Table::from_columnar(table);
		row_table.print(row_table.table());
		dump_index(index);
		std::cout << "Dump Reverted Table\n";
		Table reverted_row_table = Table::from_columnar(reverted_table);
		reverted_row_table.print(reverted_row_table.table());
	}

	REQUIRE(tables_match(table, index, inputs));
	REQUIRE(equal_columnar_tables(table, reverted_table));
}

TEST_CASE("Test conversion from columnar (full)") {
	const std::string csv_path = "tests/test_sets/full.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& table = inputs[0];
	ColumnarIndex index = ColumnarIndex::from_columnar(table);
	ColumnarTable reverted_table = index.to_columnar(inputs);

	if (DEBUG) {
		std::cout << "Dump Original Table\n";
		Table row_table = Table::from_columnar(table);
		row_table.print(row_table.table());
		dump_index(index);
		std::cout << "Dump Reverted Table\n";
		Table reverted_row_table = Table::from_columnar(reverted_table);
		reverted_row_table.print(reverted_row_table.table());
	}

	REQUIRE(tables_match(table, index, inputs));
	REQUIRE(equal_columnar_tables(table, reverted_table));
}

TEST_CASE("Test index scan") {
	const std::string csv_path = "tests/test_sets/full.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	Attributes output_attrs = {
		{0,DataType::VARCHAR},
		{3,DataType::VARCHAR},
		{4,DataType::VARCHAR},
		{6,DataType::VARCHAR},
		{7,DataType::VARCHAR},
		{8,DataType::VARCHAR},
	};
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& columnar_table = inputs[0];

	ColumnarIndex filtered_index = ColumnarIndex::index_scan(columnar_table, 0, output_attrs);
	ColumnarTable filtered_columnar = filtered_index.to_columnar(inputs);
	Table filtered_row_result = Table::from_columnar(filtered_columnar);

	auto filtered_row_expected = Table::copy_scan(columnar_table, output_attrs);

	if (DEBUG) {
		dump_index(filtered_index);
		std::cout << "Dump Reverted Table\n";
		Table dump_table = Table::from_columnar(filtered_columnar);
		dump_table.print(dump_table.table());
	}

	REQUIRE(filtered_row_result.number_rows() == filtered_row_expected.size());
	REQUIRE(filtered_row_result.number_cols() == (filtered_row_expected.empty() ? 0 : filtered_row_expected[0].size()));

	for (size_t row_idx = 0; row_idx < filtered_row_result.number_rows(); row_idx++) {
		REQUIRE(filtered_row_expected[row_idx].size() == filtered_row_result.number_cols());
		for (size_t col_idx = 0; col_idx < filtered_row_result.number_cols(); col_idx++) {
			if (filtered_row_result.table()[row_idx][col_idx] != filtered_row_expected[row_idx][col_idx]) {
				if (DEBUG) std::cout << "Mismatch at row " << row_idx << " col " << col_idx << '\n';
			}
			REQUIRE(filtered_row_result.table()[row_idx][col_idx] == filtered_row_expected[row_idx][col_idx]);
		}
	}
}

TEST_CASE("Get row") {
	const std::string csv_path = "tests/test_sets/full.csv";
	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<ColumnarTable> inputs;
	inputs.push_back(Table::from_csv(attributes, csv_path, NULL));
	ColumnarTable& columnar_table = inputs[0];
	ColumnarIndex index = ColumnarIndex::from_columnar(columnar_table);
	Table row_table = Table::from_columnar(columnar_table);

	for (size_t row_idx = 0; row_idx < row_table.number_rows(); row_idx++) {
		std::vector<value_t> row = index.get_row(row_idx);
		for (size_t col_idx = 0; col_idx < row_table.number_cols(); col_idx++) {
			const auto& expected_value = row_table.table()[row_idx][col_idx];

			if (columnar_table.columns[col_idx].type == DataType::INT32) {
				if (std::holds_alternative<int32_t>(expected_value)) {
					REQUIRE(resolve_int32(row[col_idx]) == std::get<int32_t>(expected_value));
					if (DEBUG) std::cout << resolve_int32(row[col_idx]) << " ";
				}
				else {
					if (DEBUG) std::cout << "NULL ";
				}
			}
			else if (columnar_table.columns[col_idx].type == DataType::VARCHAR) {
				if (std::holds_alternative<std::string>(expected_value)) {
					std::string expected_str = std::get<std::string>(expected_value);
					std::string actual_str = index.materialize_varchar(inputs, row[col_idx]);
					REQUIRE(actual_str == expected_str);
					if (DEBUG) std::cout << actual_str << " ";
				}
				else {
					if (DEBUG) std::cout << "NULL ";
				}
			}
		}
		if (DEBUG) std::cout << std::endl;
	}
}

TEST_CASE("Join") {
	const std::string csv_path_left = "tests/test_sets/left.csv";
	const std::string csv_path_right = "tests/test_sets/right.csv";
	const std::string csv_path_result = "tests/test_sets/result.csv";
	std::vector<ColumnarTable> inputs;
	inputs.emplace_back(Table::from_csv(infer_attributes_from_csv(csv_path_left), csv_path_left, NULL));
	inputs.emplace_back(Table::from_csv(infer_attributes_from_csv(csv_path_right), csv_path_right, NULL));
	ColumnarTable& left_table = inputs[0];
	ColumnarTable& right_table = inputs[1];
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_table, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_table, 1);
	REQUIRE(tables_match(left_table, left_index, inputs));
	REQUIRE(tables_match(right_table, right_index, inputs));

	Attributes output_attrs;
	size_t col_idx = 0;
	for (const auto& column : left_index.columns)
		output_attrs.emplace_back(col_idx++, column.type);
	for (const auto& column : right_index.columns)
		output_attrs.emplace_back(col_idx++, column.type);

	ColumnarIndex result_index;
	IndexJoin index_join{
		.build_left = true,
		.left = left_index,
		.right = right_index,
		.results = result_index,
		.left_col = 0,
		.right_col = 0,
		.output_attrs = output_attrs
	};

	index_join.run();
	ColumnarTable result_table = result_index.to_columnar(inputs);

	if (DEBUG) {
		dump_index(result_index);
		std::cout << "Dump Result Table\n";
		Table row_table = Table::from_columnar(result_table);
		row_table.print(row_table.table());
	}
	ColumnarTable expected_table = Table::from_csv(infer_attributes_from_csv(csv_path_result), csv_path_result, NULL);
	if (DEBUG) {
		std::cout << "Dump Expected Table\n";
		Table expected_row_table = Table::from_columnar(expected_table);
		expected_row_table.print(expected_row_table.table());
	}

	REQUIRE(equal_columnar_tables(expected_table, result_table));
}

TEST_CASE("IndexJoin - Simple join") {
	std::vector<std::vector<Data>> data{ {1,}, {2,}, {3,} };
	std::vector<DataType> types{ DataType::INT32 };
	Table t(data, types);
	ColumnarTable left_col = t.to_columnar();
	ColumnarTable right_col = t.to_columnar();
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	Attributes output_attrs = { {0, DataType::INT32}, {1, DataType::INT32} };
	ColumnarIndex result_index;
	IndexJoin join{ true, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();
	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));
	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 3);
	auto row_table = Table::from_columnar(result_table);
	auto& rows = row_table.table();
	std::sort(rows.begin(), rows.end());
	REQUIRE(rows == std::vector<std::vector<Data>>{ {1, 1, }, { 2,2, }, { 3,3, } });
}

TEST_CASE("IndexJoin - 3-way join") {
	using namespace std::string_literals;
	std::vector<std::vector<Data>> data1{ {1,"a"s}, {2,"b"s}, {3,"c"s} };
	std::vector<std::vector<Data>> data2{ {1,"x"s}, {2,"y"s} };
	std::vector<std::vector<Data>> data3{ {1,"u"s}, {2,"v"s}, {3,"w"s} };
	std::vector<DataType> types{ DataType::INT32, DataType::VARCHAR };
	Table t1(data1, types), t2(data2, types), t3(data3, types);
	ColumnarTable c1 = t1.to_columnar();
	ColumnarTable c2 = t2.to_columnar();
	ColumnarTable c3 = t3.to_columnar();
	ColumnarIndex i1 = ColumnarIndex::from_columnar(c1, 0);
	ColumnarIndex i2 = ColumnarIndex::from_columnar(c2, 1);
	ColumnarIndex i3 = ColumnarIndex::from_columnar(c3, 2);

	Attributes out12;
	out12.emplace_back(0, DataType::INT32);
	out12.emplace_back(1, DataType::VARCHAR);
	ColumnarIndex r12;
	IndexJoin j12{ false, i1, i2, r12, 0, 0, out12 };
	j12.run();

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(c1));
	inputs.push_back(std::move(c2));
	inputs.push_back(std::move(c3));
	ColumnarTable c12 = r12.to_columnar(inputs);

	if (DEBUG) {
		dump_index(r12);
		std::cout << "Dump Result Table\n";
		Table row_table = Table::from_columnar(c12);
		row_table.print(row_table.table());
	}

	REQUIRE(c12.num_rows == 2);
	REQUIRE(c12.columns.size() == 2);
	REQUIRE(c12.columns[0].type == DataType::INT32);
	REQUIRE(c12.columns[1].type == DataType::VARCHAR);
	auto rows12 = Table::from_columnar(c12).table();
	std::sort(rows12.begin(), rows12.end());
	REQUIRE(rows12 == std::vector<std::vector<Data>>{
		{1, "a"s},
		{ 2,"b"s },
	});

	Attributes out123;
	out123.emplace_back(0, DataType::INT32);
	out123.emplace_back(1, DataType::VARCHAR);
	out123.emplace_back(3, DataType::VARCHAR);
	ColumnarIndex r123;
	IndexJoin j123{ false, r12, i3, r123, 0, 0, out123 };
	j123.run();

	ColumnarTable result_table = r123.to_columnar(inputs);

	if (DEBUG) {
		dump_index(r123);
		std::cout << "Dump Result Table\n";
		Table row_table = Table::from_columnar(result_table);
		row_table.print(row_table.table());
	}
	REQUIRE(result_table.num_rows == 2);
	REQUIRE(result_table.columns.size() == 3);
	REQUIRE(result_table.columns[0].type == DataType::INT32);
	REQUIRE(result_table.columns[1].type == DataType::VARCHAR);
	REQUIRE(result_table.columns[2].type == DataType::VARCHAR);
	auto rows123 = Table::from_columnar(result_table).table();
	std::sort(rows123.begin(), rows123.end());
	REQUIRE(rows123 == std::vector<std::vector<Data>>{
		{1, "a"s, "u"s},
		{ 2,"b"s,"v"s },
	});
}

TEST_CASE("IndexJoin - Empty join") {
	ColumnarTable left_col;
	ColumnarTable right_col;
	left_col.columns.emplace_back(DataType::INT32);
	right_col.columns.emplace_back(DataType::INT32);
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));

	REQUIRE(tables_match(inputs[0], left_index, inputs));
	REQUIRE(tables_match(inputs[1], right_index, inputs));

	Attributes output_attrs = { {0, DataType::INT32}, {1, DataType::INT32} };
	ColumnarIndex result_index;
	IndexJoin join{ true, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();

	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 0);
	REQUIRE(result_table.columns.size() == 2);
	REQUIRE(result_table.columns[0].type == DataType::INT32);
	REQUIRE(result_table.columns[1].type == DataType::INT32);
}

TEST_CASE("IndexJoin - One line join") {
	std::vector<std::vector<Data>> data{ {1,} };
	std::vector<DataType> types{ DataType::INT32 };
	Table t(data, types);
	ColumnarTable left_col = t.to_columnar();
	ColumnarTable right_col = t.to_columnar();
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));

	REQUIRE(tables_match(inputs[0], left_index, inputs));
	REQUIRE(tables_match(inputs[1], right_index, inputs));

	Attributes output_attrs = { {0, DataType::INT32}, {1, DataType::INT32} };
	ColumnarIndex result_index;
	IndexJoin join{ true, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();

	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 1);
	REQUIRE(result_table.columns.size() == 2);
	auto row_table = Table::from_columnar(result_table);
	REQUIRE(row_table.table() == std::vector<std::vector<Data>>{ {1, 1, } });
}

TEST_CASE("IndexJoin - Empty Result") {
	std::vector<std::vector<Data>> data1{ {1,}, {2,}, {3,} };
	std::vector<std::vector<Data>> data2{ {4,}, {5,}, {6,} };
	std::vector<DataType> types{ DataType::INT32 };
	Table t1(data1, types), t2(data2, types);
	ColumnarTable left_col = t1.to_columnar();
	ColumnarTable right_col = t2.to_columnar();
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));

	Attributes output_attrs = { {0, DataType::INT32}, {1, DataType::INT32} };
	ColumnarIndex result_index;
	IndexJoin join{ true, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();

	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 0);
}

TEST_CASE("IndexJoin - Multiple same keys") {
	std::vector<std::vector<Data>> data{ {1,}, {1,}, {2,}, {3,} };
	std::vector<DataType> types{ DataType::INT32 };
	Table t(data, types);
	ColumnarTable left_col = t.to_columnar();
	ColumnarTable right_col = t.to_columnar();
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));

	Attributes output_attrs = { {0, DataType::INT32}, {1, DataType::INT32} };
	ColumnarIndex result_index;
	IndexJoin join{ true, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();

	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 6);
	auto rows = Table::from_columnar(result_table).table();
	std::sort(rows.begin(), rows.end());
	REQUIRE(rows == std::vector<std::vector<Data>>{
		{1, 1, }, { 1,1, }, { 1,1, }, { 1,1, }, { 2,2, }, { 3,3, },
	});
}

TEST_CASE("IndexJoin - NULL keys") {
	std::vector<std::vector<Data>> data{
		{1               },
		{1               },
		{std::monostate{}},
		{2               },
		{3               },
	};
	std::vector<DataType> types{ DataType::INT32 };
	Table t(data, types);
	ColumnarTable left_col = t.to_columnar();
	ColumnarTable right_col = t.to_columnar();
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));

	Attributes output_attrs = { {0, DataType::INT32}, {1, DataType::INT32} };
	ColumnarIndex result_index;
	IndexJoin join{ true, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();

	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 6);
	auto rows = Table::from_columnar(result_table).table();
	std::sort(rows.begin(), rows.end());
	REQUIRE(rows == std::vector<std::vector<Data>>{
		{1, 1, }, { 1,1, }, { 1,1, }, { 1,1, }, { 2,2, }, { 3,3, },
	});
}

TEST_CASE("IndexJoin - Multiple columns") {
	using namespace std::string_literals;
	std::vector<std::vector<Data>> data{
		{1, "xxx"s},
		{1, "yyy"s},
		{std::monostate{}, "zzz"s},
		{2, "uuu"s},
		{3, "vvv"s},
	};
	std::vector<DataType> types{ DataType::INT32, DataType::VARCHAR };
	Table t(data, types);
	ColumnarTable left_col = t.to_columnar();
	ColumnarTable right_col = t.to_columnar();
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));

	Attributes output_attrs = { {0, DataType::INT32}, {2, DataType::INT32}, {1, DataType::VARCHAR} };
	ColumnarIndex result_index;
	IndexJoin join{ true, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();

	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 6);
	auto rows = Table::from_columnar(result_table).table();
	std::sort(rows.begin(), rows.end());
	REQUIRE(rows == std::vector<std::vector<Data>>{
		{1, 1, "xxx"s}, { 1,1,"xxx"s }, { 1,1,"yyy"s }, { 1,1,"yyy"s }, { 2,2,"uuu"s }, { 3,3,"vvv"s },
	});
}

TEST_CASE("IndexJoin - Build on right") {
	using namespace std::string_literals;
	std::vector<std::vector<Data>> data{
		{1, "xxx"s},
		{1, "yyy"s},
		{std::monostate{}, "zzz"s},
		{2, "uuu"s},
		{3, "vvv"s},
	};
	std::vector<DataType> types{ DataType::INT32, DataType::VARCHAR };
	Table t(data, types);
	ColumnarTable left_col = t.to_columnar();
	ColumnarTable right_col = t.to_columnar();
	ColumnarIndex left_index = ColumnarIndex::from_columnar(left_col, 0);
	ColumnarIndex right_index = ColumnarIndex::from_columnar(right_col, 1);

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(left_col));
	inputs.push_back(std::move(right_col));

	Attributes output_attrs = { {0, DataType::INT32}, {2, DataType::INT32}, {1, DataType::VARCHAR} };
	ColumnarIndex result_index;
	IndexJoin join{ false, left_index, right_index, result_index, 0, 0, output_attrs };
	join.run();

	ColumnarTable result_table = result_index.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 6);
	auto rows = Table::from_columnar(result_table).table();
	std::sort(rows.begin(), rows.end());
	REQUIRE(rows == std::vector<std::vector<Data>>{
		{1, 1, "xxx"s}, { 1,1,"xxx"s }, { 1,1,"yyy"s }, { 1,1,"yyy"s }, { 2,2,"uuu"s }, { 3,3,"vvv"s },
	});
}

TEST_CASE("IndexJoin - leftdeep 2-level join") {
	std::vector<std::vector<Data>> data{ {1,}, {2,}, {3,} };
	std::vector<DataType> types{ DataType::INT32 };
	Table t(data, types);
	ColumnarTable c1 = t.to_columnar();
	ColumnarTable c2 = t.to_columnar();
	ColumnarTable c3 = t.to_columnar();
	ColumnarIndex i1 = ColumnarIndex::from_columnar(c1, 0);
	ColumnarIndex i2 = ColumnarIndex::from_columnar(c2, 1);
	ColumnarIndex i3 = ColumnarIndex::from_columnar(c3, 2);

	Attributes out12 = { {0, DataType::INT32}, {1, DataType::INT32} };
	ColumnarIndex r12;
	IndexJoin j12{ true, i1, i2, r12, 0, 0, out12 };
	j12.run();

	Attributes out123 = { {0, DataType::INT32}, {1, DataType::INT32}, {2, DataType::INT32} };
	ColumnarIndex r123;
	IndexJoin j123{ false, r12, i3, r123, 0, 0, out123 };
	j123.run();

	std::vector<ColumnarTable> inputs;
	inputs.push_back(std::move(c1));
	inputs.push_back(std::move(c2));
	inputs.push_back(std::move(c3));

	ColumnarTable result_table = r123.to_columnar(inputs);
	REQUIRE(result_table.num_rows == 3);
	auto rows = Table::from_columnar(result_table).table();
	std::sort(rows.begin(), rows.end());
	REQUIRE(rows == std::vector<std::vector<Data>>{ {1, 1, 1, }, { 2,2,2, }, { 3,3,3, } });
}
