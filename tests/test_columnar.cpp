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

value_t int_to_valt(int32_t value)
{
	// to be implemented
	std::cout << "VALUE:" << value << std::endl;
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
			++row_idx;
		}
	}
}

// TODO: change return type to Table
std::vector<std::vector<value_t>> my_from_columnar(const ColumnarTable &table)
{
	namespace views = ranges::views;
	std::vector<std::vector<value_t>> results(table.num_rows, std::vector<value_t>(table.columns.size(), value_t{}));
	std::vector<DataType> types(table.columns.size());

	for (size_t column_idx = 0; column_idx < table.columns.size(); ++column_idx)
	{
		auto &column = table.columns[column_idx];
		types[column_idx] = column.type;
		size_t row_idx = 0;
		for (auto *page : column.pages | views::transform([](auto *page)
														  { return page->data; }))
		{
			switch (column.type)
			{
			case DataType::INT32:
			{
				handle_int(table, page, row_idx, column_idx, results);
				break;
			}
			case DataType::VARCHAR:
			{
				// handle this shit too
				// handle_varchar(table, page, row_idx, column_idx, results);
				break;
			}
			}
		}
	}

	return results;
}

using RowTable = std::vector<std::vector<value_t>>;
using Iterator = RowTable::iterator;

// RowTable my_from_columnar(const ColumnarTable& column_table)
// {
// 	RowTable my_row_table(3, std::vector<value_t>(3));
// 	return my_row_table;
// }

TEST_CASE("Test columnar table", "")
{
	const std::string csv_path = "tests/test_set_columnar.csv";

	std::vector<struct Attribute> attributes;
	attributes.push_back({DataType::INT32, "col1"});
	attributes.push_back({DataType::INT32, "col2"});
	attributes.push_back({DataType::INT32, "col3"});
	attributes.push_back({DataType::INT32, "col4"});
	attributes.push_back({DataType::INT32, "col5"});
	attributes.push_back({DataType::INT32, "col6"});
	attributes.push_back({DataType::INT32, "col7"});
	attributes.push_back({DataType::INT32, "col8"});
	attributes.push_back({DataType::INT32, "col9"});
	attributes.push_back({DataType::INT32, "col10"});
	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);

	DumpTable dump_table(&column_table);
	dump_table.dump(std::cout);
	std::cout << std::endl;

	RowTable my_row_table;
	my_row_table = my_from_columnar(column_table);

	auto row_table = Table::from_columnar(column_table);

	std::cout << "row table" << std::endl;

	for (size_t i = 0; i < row_table.table().size(); i++)
	{
		for (size_t j = 0; j < row_table.table()[i].size(); j++)
		{
			int32_t my_value = resolve_int32(my_row_table[i][j]);
			int32_t value = std::get<int32_t>(row_table.table()[i][j]);
			std::cout << my_value << '/';
			std::cout << value << ' ';
			REQUIRE(my_value == value);
		}
		std::cout << std::endl;
	}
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
}

TEST_CASE("Test value_t for int32", "[value_t]")
{
	int32_t x = 45;
	value_t v = make_int32(x);
	x=0;
	x=resolve_int32(v);
	REQUIRE(x==45);
	REQUIRE(!is_varchar(v));
}

TEST_CASE("Test value_t for int32 max value", "[value_t]")
{
	int32_t x = 2147483647; //2^31 - 1
	value_t v = make_int32(x);
	x=0;
	x=resolve_int32(v);
	REQUIRE(x==2147483647);
	REQUIRE(!is_varchar(v));
}