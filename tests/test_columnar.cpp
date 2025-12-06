#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <string.h>
#include <algorithm>
#include <random>
#include <atomic>
#include <variant>
#include <iostream>
#include "table.h"
#include "attribute.h"

#ifdef USE_ROBIN
#include "hash/RobinHash.hpp"
#elif defined(USE_HOPSCOTCH)
#include "hash/HopscotchHash.hpp"
#elif defined(USE_CUCKOO)
#include "hash/CuckooHash.hpp"
#else
#include "hash/STLHash.hpp"
#endif

#include <charconv>

#include <common.h>
#include <csv_parser.h>
#include <inner_column.h>
#include <plan.h>

#include "value_t.h"

#if !defined(TEAMOPT_USE_DUCKDB) || defined(TEAMOPT_BUILD_CACHE)
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#endif

bool get_bitmap(const uint8_t *bitmap, uint16_t idx);

// credit to efthymi for this one
std::vector<struct Attribute>
infer_attributes_from_csv(const std::string& csv_path) {
    std::ifstream file(csv_path);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open CSV file: " + csv_path);
    }

    std::string header_line;
    std::getline(file, header_line);

    std::vector<std::string> column_names;
    std::istringstream header_stream(header_line);
    std::string column_name;
    while (std::getline(header_stream, column_name, ',')) {
        column_names.push_back(column_name);
    }

    std::vector<DataType> inferred_types(column_names.size(), DataType::INT32);

    // Read a sample of rows to infer types
    std::string data_line;
    int sample_rows = 0;
    while (std::getline(file, data_line) && sample_rows < 10) {
        std::istringstream data_stream(data_line);
        std::string value;
        size_t col_idx = 0;

        while (std::getline(data_stream, value, ',') &&
            col_idx < column_names.size()) {
            // If already marked as VARCHAR, skip
            if (inferred_types[col_idx] == DataType::VARCHAR) {
                col_idx++;
                continue;
            }

            // Try to parse as int32
            int32_t int_val;
            auto [ptr, ec] =
                std::from_chars(value.data(), value.data() + value.size(), int_val);

            // If parsing fails or doesn't consume entire value, it's a VARCHAR
            if (ec != std::errc() || ptr != value.data() + value.size()) {
                inferred_types[col_idx] = DataType::VARCHAR;
            }

            col_idx++;
        }
        sample_rows++;
    }

    // Build attributes vector
    std::vector<struct Attribute> attributes;
    for (size_t i = 0; i < column_names.size(); i++) {
        attributes.push_back({ inferred_types[i], column_names[i] });
    }

    return attributes;
}

value_t int_to_valt(int32_t value)
{
	// to be implemented
	// std::cout << "VALUE:" << value << std::endl;
	return make_int32(value);
}

void insert_val(value_t val, size_t row_idx, size_t column_idx, std::vector<std::vector<value_t>> &results)
{
	results[row_idx][column_idx] = val; // might need a transfer function
										// results[row_idx][column_idx].emplace<value_t>(std::move(val));
}

// handles (entire page? of) integers and inserts them to row-table
void handle_int(const ColumnarTable &table, std::byte *page, size_t &row_idx, size_t &column_idx, std::vector<std::vector<value_t>> &results)
{
	auto num_rows = *reinterpret_cast<uint16_t *>(page);
	auto *data_begin = reinterpret_cast<int32_t *>(page + 4);
	auto *bitmap = reinterpret_cast<uint8_t *>(page + PAGE_SIZE - (num_rows + 7) / 8);
	uint16_t data_idx = 0;
	for (uint16_t i = 0; i < num_rows; ++i)
	{
		if (get_bitmap(bitmap, i))
		{
			auto value = data_begin[data_idx++];
			if (row_idx >= table.num_rows)
			{
				throw std::runtime_error("row_idx");
			}
			// insert value in results[row_idx++][column_idx]
			value_t val = int_to_valt(value);
			insert_val(val, row_idx++, column_idx, results);
		}
		else
		{
			insert_val(VALTNAN, row_idx, column_idx, results);
			++row_idx;
		}
	}
}

// ++++ FROM HERE ++++

// change to something faster / less wastefull
void update_value_t_varchar(value_t &v, uint16_t size)
{
	uint8_t column_idx;
	uint32_t page_idx;
	uint16_t page_offset;
	uint16_t string_size;

	resolve_varchar(v, column_idx, page_idx, page_offset, string_size);
	string_size += size;
	v = make_varchar(column_idx, page_idx, page_offset, string_size);
}

// note: one idea: initialize table to null strings (similar to variant)
// hanldes (entire page? of) strings and inserts them to row-table
void handle_varchar(const ColumnarTable &table, std::byte *page, size_t page_idx, size_t &row_idx, size_t &column_idx, std::vector<std::vector<value_t>> &results)
{
	// std::cout << "varchar handler start" << std::endl;
	auto num_rows = *reinterpret_cast<uint16_t *>(page);
	// std::cout << "num_rows: " << num_rows << std::endl;
	if (num_rows == 0xffff)
	{ // string overflows
		auto num_chars = *reinterpret_cast<uint16_t *>(page + 2);
		auto *data_begin = reinterpret_cast<char *>(page + 4);
		std::string value{data_begin, data_begin + num_chars};
		if (row_idx >= table.num_rows)
		{
			throw std::runtime_error("row_idx");
		}
		// NEW IDEA: insert value_t with current info
		value_t val_str = make_varchar(column_idx, page_idx, 4, num_chars);
		results[row_idx++][column_idx] = val_str;
	}
	else if (num_rows == 0xfffe)
	{ // continuation from wrap
		auto num_chars = *reinterpret_cast<uint16_t *>(page + 2);
		auto *data_begin = reinterpret_cast<char *>(page + 4);
		value_t str_val = results[row_idx - 1][column_idx];
		// check and error
		// update value_t
		update_value_t_varchar(str_val, num_chars);
		// NOTE: now i am working with value_t modification. Why? I was afraid that passing a parameter string would break with threads
		results[row_idx - 1][column_idx] = str_val;
	}
	else
	{
		auto num_non_null = *reinterpret_cast<uint16_t *>(page + 2);
		auto *offset_begin = reinterpret_cast<uint16_t *>(page + 4);
		auto *data_begin = reinterpret_cast<char *>(page + 4 + num_non_null * 2);
		auto *string_begin = data_begin;
		auto *bitmap = reinterpret_cast<uint8_t *>(page + PAGE_SIZE - (num_rows + 7) / 8);
		uint16_t data_idx = 0;
		uint16_t save_offset;
		uint16_t save_size;
		for (uint16_t i = 0; i < num_rows; i++)
		{
			if (get_bitmap(bitmap, i))
			{
				auto offset = offset_begin[data_idx++];
				std::string value{string_begin, data_begin + offset};
				save_offset = string_begin - (char *)page;
				save_size = (data_begin + offset) - string_begin;
				string_begin = data_begin + offset;
				if (row_idx >= table.num_rows)
				{
					throw std::runtime_error("row_idx");
				}
				// insert to results[row_idx++][column_idx]
				// i suppose we don't get overflow strings here
				value_t val_str = make_varchar(column_idx, page_idx, save_offset, save_size);
				results[row_idx++][column_idx] = val_str;
				// convert
				// insert it
			}
			else
			{
				++row_idx;
			}
		}
	}
}

// ++++ TO HERE ++++
// ++++ conversion func ++++
std::string materialize_string(std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> &row_table, size_t i, size_t j)
{
	// retrieve value_t
	value_t val = row_table.second[i][j];

	uint8_t column_idx;
	uint32_t page_idx;
	uint16_t page_offset;
	uint16_t string_size;

	// retrieve string location data from value_t
	resolve_varchar(val, column_idx, page_idx, page_offset, string_size);

	if (string_size == 0)
	{
		std::string empty = "";
		return empty;
	}

	const ColumnarTable *col_table = row_table.first[column_idx];
	auto &column = col_table->columns[column_idx];
	// TODO: check types?

	// TODO: Handle case of multiple pages per string // done? further testing (works for 2 pages) (works for 3 pages as well)
	// docs say 8192 - 7 = 8185
	// testing says the page holds 8188
	if (string_size > 8185)
	{

		uint16_t size_remains = string_size;
		uint16_t curr_size;
		uint32_t curr_page = page_idx;
		std::string final_value;
		while (size_remains > 0)
		{
			curr_size = 8188;
			if (size_remains < curr_size)
			{
				curr_size = size_remains;
			}
			auto *page = column.pages[curr_page];
			auto *data_begin = reinterpret_cast<char *>(page);
			data_begin += 4; // fixed offset?
			final_value.insert(final_value.end(), data_begin, data_begin + curr_size);
			size_remains -= curr_size;
		}
		return final_value;
	}
	else
	{
		auto *page = column.pages[page_idx];

		// materialize the string
		auto *data_begin = reinterpret_cast<char *>(page);
		data_begin += page_offset;
		std::string final_value{data_begin, data_begin + string_size};

		// return the string
		return final_value;
	}
}

bool materialize_int32(std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> &row_table, size_t i, size_t j, int32_t &value)
{
	value_t val = row_table.second[i][j];
	if (val.bits == VALTNAN.bits)
	{
		return false;
	}
	value = resolve_int32(val);
	return true;
}
// ++++ conversion done ++++

// explicit empty string value_t, instead of empty value_t (value_t{})
value_t valt_empty = make_varchar(0, 0, 0, 0);

// TODO: change return type to Table
std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> my_from_columnar(const ColumnarTable &table)
{
	namespace views = ranges::views;
	std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> results(std::vector<const ColumnarTable*>(table.num_rows, &table),std::vector<std::vector<value_t>>(table.num_rows, std::vector<value_t>(table.columns.size(), valt_empty))); // changed (value_t{}) -> (valt_empty) to ensure correct null string handling
	std::vector<DataType> types(table.columns.size());

	for (size_t column_idx = 0; column_idx < table.columns.size(); ++column_idx)
	{
		auto &column = table.columns[column_idx];
		types[column_idx] = column.type;
		size_t row_idx = 0;
		size_t page_idx = 0;
		for (auto *page : column.pages | views::transform([](auto *page)
														  { return page->data; }))
		{
			switch (column.type)
			{
			case DataType::INT32:
			{
				handle_int(table, page, row_idx, column_idx, results.second);
				break;
			}
			case DataType::VARCHAR:
			{
				// handle this shit too
				// std::cout << "calling varchar handler" << std::endl;
				handle_varchar(table, page, page_idx, row_idx, column_idx, results.second);
				break;
			}
			}
			page_idx++;
		}
	}

	return results;
}

using RowTable = std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>>;
// using Iterator = RowTable::iterator;

// RowTable my_from_columnar(const ColumnarTable& column_table)
// {
// 	RowTable my_row_table(3, std::vector<value_t>(3));
// 	return my_row_table;
// }

TEST_CASE("Test columnar table", "")
{
	const std::string csv_path = "tests/test_set_columnar.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);

	RowTable my_row_table;
	my_row_table = my_from_columnar(column_table);

	auto row_table = Table::from_columnar(column_table);

	for (size_t i = 0; i < row_table.table().size(); i++)
	{
		for (size_t j = 0; j < row_table.table()[i].size(); j++)
		{
			int32_t my_value = resolve_int32(my_row_table.second[i][j]);
			int32_t value = std::get<int32_t>(row_table.table()[i][j]);
			REQUIRE(my_value == value);
		}
	}

	std::cout << "test 1 done" <<std::endl;
}

TEST_CASE("Test value_t for varchar", "[value_t]")
{
	uint8_t column_idx = 4;
	uint32_t page_idx = 3;
	uint16_t page_offset = 23;
	uint16_t string_size = 123;
	value_t v = make_varchar(column_idx, page_idx, page_offset, string_size);
	column_idx = 0;
	page_idx = 0;
	page_offset = 0;
	string_size = 0;
	resolve_varchar(v, column_idx, page_idx, page_offset, string_size);
	REQUIRE(column_idx == 4);
	REQUIRE(page_idx == 3);
	REQUIRE(page_offset == 23);
	REQUIRE(string_size == 123);
	REQUIRE(is_varchar(v));

	std::cout << "test 2 done" <<std::endl;
}

TEST_CASE("Test value_t for varchar max values", "[value_t]")
{
	uint8_t column_idx = 63;
	uint32_t page_idx = 268435455;
	uint16_t page_offset = 8191;
	uint16_t string_size = 65535;
	value_t v = make_varchar(column_idx, page_idx, page_offset, string_size);
	column_idx = 0;
	page_idx = 0;
	page_offset = 0;
	string_size = 0;
	resolve_varchar(v, column_idx, page_idx, page_offset, string_size);
	REQUIRE(column_idx == 63);
	REQUIRE(page_idx == 268435455);
	REQUIRE(page_offset == 8191);
	REQUIRE(string_size == 65535);
	REQUIRE(is_varchar(v));

	std::cout << "test 3 done" <<std::endl;
}

TEST_CASE("Test value_t for int32", "[value_t]")
{
	int32_t x = 45;
	value_t v = make_int32(x);
	x = 0;
	x = resolve_int32(v);
	REQUIRE(x == 45);
	REQUIRE(!is_varchar(v));

	std::cout << "test 4 done" <<std::endl;
}

TEST_CASE("Test value_t for int32 max value", "[value_t]")
{
	int32_t x = 2147483647; // 2^31 - 1
	value_t v = make_int32(x);
	x = 0;
	x = resolve_int32(v);
	REQUIRE(x == 2147483647);
	REQUIRE(!is_varchar(v));

	std::cout << "test 5 done" <<std::endl;
}

TEST_CASE("Test columnar table with strings", "[strings]")
{
	const std::string csv_path = "tests/test_set_columnar_strings.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	RowTable my_row_table;
	my_row_table = my_from_columnar(column_table);

	auto row_table = Table::from_columnar(column_table);

	for (size_t i = 0; i < row_table.table().size(); i++)
	{
		for (size_t j = 0; j < row_table.table()[i].size(); j++)
		{
			if (j == 0)
			{
				int32_t value = std::get<int32_t>(row_table.table()[i][j]);

				int32_t my_value = resolve_int32(my_row_table.second[i][j]);

				REQUIRE(my_value == value);
			}
			else
			{
				std::string value = std::get<std::string>(row_table.table()[i][j]);

				std::string my_value = materialize_string(my_row_table, i, j);

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 6 done" <<std::endl;
}

TEST_CASE("Test columnar table with null strings", "[strings]")
{
	const std::string csv_path = "tests/test_set_columnar_null_strings.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	RowTable my_row_table;
	my_row_table = my_from_columnar(column_table);

	auto row_table = Table::from_columnar(column_table);


	for (size_t i = 0; i < row_table.table().size(); i++)
	{
		for (size_t j = 0; j < row_table.table()[i].size(); j++)
		{
			if (j != 1)
			{
				int32_t value = std::get<int32_t>(row_table.table()[i][j]);

				int32_t my_value = resolve_int32(my_row_table.second[i][j]);

				REQUIRE(my_value == value);
			}
			else
			{
				std::string val;
				std::visit(
					[&](const auto &value)
					{
						using T = std::decay_t<decltype(value)>;
						if constexpr (std::is_same_v<T, std::string>)
						{
							return val.append(std::get<std::string>(row_table.table()[i][j]));
						}
						else
						{
							return val;
						}
					},
				row_table.table()[i][j]);

				std::string value = val;

				std::string my_value = materialize_string(my_row_table, i, j);

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 7 done" <<std::endl;
}

TEST_CASE("Test columnar table with production csv", "[complete csv]")
{
	const std::string csv_path = "imdb/title.csv";

	std::vector<struct Attribute> attributes;
	attributes.push_back({DataType::INT32, "col1"});
	attributes.push_back({DataType::VARCHAR, "col2"});
	attributes.push_back({DataType::VARCHAR, "col3"});
	attributes.push_back({DataType::INT32, "col4"});
	attributes.push_back({DataType::INT32, "col5"});
	attributes.push_back({DataType::INT32, "col6"});
	attributes.push_back({DataType::VARCHAR, "col7"});
	attributes.push_back({DataType::INT32, "col8"});
	attributes.push_back({DataType::INT32, "col9"});
	attributes.push_back({DataType::INT32, "col10"});
	attributes.push_back({DataType::VARCHAR, "col11"});
	attributes.push_back({DataType::VARCHAR, "col12"});
	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);

	RowTable my_row_table;
	my_row_table = my_from_columnar(column_table);

	auto row_table = Table::from_columnar(column_table);

	for (size_t i = 0; i < row_table.table().size(); i++)
	{
		for (size_t j = 0; j < row_table.table()[i].size(); j++)
		{
			if (attributes[j].type == DataType::INT32)
			{
				int32_t val;
				bool flag = false;
				int check = 0;
				std::visit(
					[&](const auto &value)
					{
						using T = std::decay_t<decltype(value)>;
						if constexpr (std::is_same_v<T, int32_t>)
						{
							return val = std::get<int32_t>(row_table.table()[i][j]);
						}
						else
						{
							flag = true;
							return 0;
						}
					},
					row_table.table()[i][j]);
				if (flag)
				{
					check++;
				}

				int32_t my_value;
				materialize_int32(my_row_table, i, j, my_value);

				if (!materialize_int32(my_row_table, i, j, my_value))
				{
					flag = true;
					check++;
				}

				if (!flag)
				{
					REQUIRE(my_value == val); // if not null, check the values
				}
				else
				{
					REQUIRE(check == 2); // if null, check that both are null
				}
			}
			else
			{
				std::string val;
				std::visit(
					[&](const auto &value)
					{
						using T = std::decay_t<decltype(value)>;
						if constexpr (std::is_same_v<T, std::string>)
						{
							return val.append(std::get<std::string>(row_table.table()[i][j]));
						}
						else
						{
							return val;
						}
					},
					row_table.table()[i][j]);

				std::string value = val;

				std::string my_value = materialize_string(my_row_table, i, j);

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 8 done" <<std::endl;
}