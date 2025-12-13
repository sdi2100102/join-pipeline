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

#include "part_1/p1_table.h"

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

TEST_CASE("Test columnar table", "")
{
	const std::string csv_path = "tests/test_set_columnar.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);

	MyRowTable::RowTable my_row_table;
	my_row_table = MyRowTable::my_from_columnar(column_table);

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


	MyRowTable::RowTable my_row_table;
	my_row_table = MyRowTable::my_from_columnar(column_table);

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

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 6 done" <<std::endl;
}


TEST_CASE("Test columnar table with longer strings", "[strings]")
{
	const std::string csv_path = "tests/test_column_csvs/test_longer_string.csv";

	// std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);
	std::vector<struct Attribute> attributes;
	attributes.push_back({DataType::INT32, "col1"});
	attributes.push_back({DataType::VARCHAR, "col2"});

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	MyRowTable::RowTable my_row_table_tmp, my_row_table;
	my_row_table = MyRowTable::my_from_columnar(column_table);
	
	// ColumnarTable col_tb = MyRowTable::my_to_columnar(my_row_table_tmp);
	// my_row_table = MyRowTable::my_from_columnar(col_tb);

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

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);

				// std::cout << "size of strings ref: " << value.size() << ", my: " << my_value.size() << std::endl;

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 6.2 done" <<std::endl;
}


TEST_CASE("Test columnar table with null strings", "[strings]")
{
	const std::string csv_path = "tests/test_set_columnar_null_strings.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	MyRowTable::RowTable my_row_table;
	my_row_table = MyRowTable::my_from_columnar(column_table);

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

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 7 done" <<std::endl;
}

TEST_CASE("Test copy scan function", "[copy_scan]") {
	const std::string csv_path = "tests/test_set_columnar_strings.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	MyRowTable::RowTable my_row_table;
	std::vector<std::tuple<size_t, DataType>> output_attrs;
	output_attrs.push_back({0, DataType::INT32});
	output_attrs.push_back({1, DataType::VARCHAR});
	my_row_table = MyRowTable::my_copy_scan(column_table, output_attrs);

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

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 7.5 done (copy scan)" <<std::endl;
}

TEST_CASE("Test copy scan function 2", "[copy_scan]") {
	const std::string csv_path = "tests/test_column_csvs/test_copy_exclude.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	MyRowTable::RowTable my_row_table;
	std::vector<std::tuple<size_t, DataType>> output_attrs;
	output_attrs.push_back({0, DataType::INT32});
	output_attrs.push_back({1, DataType::VARCHAR});
	output_attrs.push_back({2, DataType::INT32});
	output_attrs.push_back({3, DataType::VARCHAR});
	// output_attrs.push_back({4, DataType::INT32});
	my_row_table = MyRowTable::my_copy_scan(column_table, output_attrs);

	auto row_table = Table::copy_scan(column_table, output_attrs);

	for (size_t i = 0; i < my_row_table.second.size(); i++)
	{
		for (size_t j = 0; j < my_row_table.second[i].size(); j++)
		{
			if (j == 0 || j == 2)
			{
				int32_t value = std::get<int32_t>(row_table[i][j]);

				int32_t my_value = resolve_int32(my_row_table.second[i][j]);
				// std::cout << my_value << " | ";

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
							return val.append(std::get<std::string>(row_table[i][j]));
						}
						else
						{
							return val;
						}
					},
				row_table[i][j]);

				std::string value = val;

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);
				// std::cout << my_value << " | ";

				REQUIRE(my_value == value);
			}
		}
		// std::cout << std::endl;
	}

	std::cout << "test 7.5.1 done (copy scan exclusion outer column)" <<std::endl;
}

TEST_CASE("Test copy scan function 3", "[copy_scan]") {
	const std::string csv_path = "tests/test_column_csvs/test_copy_exclude.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	MyRowTable::RowTable my_row_table;
	std::vector<std::tuple<size_t, DataType>> output_attrs;
	output_attrs.push_back({0, DataType::INT32});
	output_attrs.push_back({1, DataType::VARCHAR});
	// output_attrs.push_back({2, DataType::INT32});
	output_attrs.push_back({4, DataType::INT32});
	output_attrs.push_back({3, DataType::VARCHAR}); // might have a bug here?
	my_row_table = MyRowTable::my_copy_scan(column_table, output_attrs);

	auto row_table = Table::copy_scan(column_table, output_attrs);


	for (size_t i = 0; i < my_row_table.second.size(); i++)
	{
		for (size_t j = 0; j < my_row_table.second[i].size(); j++)
		{
			if (std::get<1>(output_attrs[j]) == DataType::INT32)
			{
				int32_t value = std::get<int32_t>(row_table[i][j]);
				// std::cout << value << " / ";

				int32_t my_value = resolve_int32(my_row_table.second[i][j]);
				// std::cout << my_value << " | ";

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
							return val.append(std::get<std::string>(row_table[i][j]));
						}
						else
						{
							return val;
						}
					},
				row_table[i][j]);

				std::string value = val;
				// std::cout << value << " / ";

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);
				// std::cout << my_value << " | ";

				REQUIRE(my_value == value);
			}
		}
		// std::cout << std::endl;
	}

	std::cout << "test 7.5.2 done (copy scan exclusion inner column)" <<std::endl;
}

TEST_CASE("Test copy scan function 4 (reverse output columns)", "[copy_scan]") {
	const std::string csv_path = "tests/test_column_csvs/test_copy_exclude.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);


	MyRowTable::RowTable my_row_table;
	std::vector<std::tuple<size_t, DataType>> output_attrs;
	output_attrs.push_back({0, DataType::INT32});
	output_attrs.push_back({1, DataType::VARCHAR});
	// output_attrs.push_back({2, DataType::INT32});
	output_attrs.push_back({3, DataType::VARCHAR}); // might have a bug here?
	output_attrs.push_back({4, DataType::INT32});
	my_row_table = MyRowTable::my_copy_scan(column_table, output_attrs);

	auto row_table = Table::copy_scan(column_table, output_attrs);


	for (size_t i = 0; i < my_row_table.second.size(); i++)
	{
		for (size_t j = 0; j < output_attrs.size(); j++)
		{
			if (std::get<1>(output_attrs[j]) == DataType::INT32)
			{
				int32_t value = std::get<int32_t>(row_table[i][j]);
				// std::cout << value << " / ";

				int32_t my_value = resolve_int32(my_row_table.second[i][j]);
				// std::cout << my_value << " | ";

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
							return val.append(std::get<std::string>(row_table[i][j]));
						}
						else
						{
							return val;
						}
					},
				row_table[i][j]);

				std::string value = val;
				// std::cout << value << " / ";

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);
				// std::cout << my_value << " | ";

				REQUIRE(my_value == value);
			}
		}
		// std::cout << std::endl;
	}

	std::cout << "test 7.5.3 done (copy scan exclusion and switch columns)" <<std::endl;
}

TEST_CASE("Test to columnar (int32 only)", "[to_columnar]") {
	const std::string csv_path = "tests/test_to_col.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);

	MyRowTable::RowTable my_row_table;
	my_row_table = MyRowTable::my_from_columnar(column_table);

	ColumnarTable column_table_res = MyRowTable::my_to_columnar(my_row_table);

	
	MyRowTable::RowTable my_row_res;
	my_row_res = MyRowTable::my_from_columnar(column_table_res);

	// std::cout << "rows: " << my_row_res.second.size() << std::endl;
	// std::cout << "columns: " << my_row_res.second[0].size() << std::endl;
	// TODO: there is a size bug here, fix it! (rows get the size of columns)
	for (size_t i = 0; i < my_row_res.second.size(); i++)
	{
		for (size_t j = 0; j < my_row_res.second[0].size(); j++)
		{
			int32_t value = resolve_int32(my_row_table.second[i][j]);
			// std::cout << value << " / ";
			int32_t my_value = resolve_int32(my_row_res.second[i][j]);
			// std::cout << my_value << " | ";
			REQUIRE(my_value == value);
		}
		// std::cout << std::endl;
	}

	std::cout << "test 8 (to columnar) done" << std::endl;
}

TEST_CASE("Test to columnar (both ints and strins)", "[to_columnar]") {
	const std::string csv_path = "tests/test_to_col_w_str.csv";

	std::vector<struct Attribute> attributes = infer_attributes_from_csv(csv_path);

	ColumnarTable column_table = Table::from_csv(attributes, csv_path, NULL);

	MyRowTable::RowTable my_row_table;
	my_row_table = MyRowTable::my_from_columnar(column_table);

	ColumnarTable column_table_res = MyRowTable::my_to_columnar(my_row_table);

	
	MyRowTable::RowTable my_row_res;
	my_row_res = MyRowTable::my_from_columnar(column_table_res);

	// std::cout << "rows: " << my_row_res.second.size() << std::endl;
	// std::cout << "columns: " << my_row_res.second[0].size() << std::endl;
	// TODO: there is a size bug here, fix it! (rows get the size of columns)
	for (size_t i = 0; i < my_row_res.second.size(); i++)
	{
		for (size_t j = 0; j < my_row_res.second[0].size(); j++)
		{
			if (attributes[j].type == DataType::INT32)
			{
				bool flag = false;
				int check = 0;
				int32_t value;
				if (!MyRowTable::materialize_int32(my_row_table, i, j, value)) {
					flag = true;
					check++;
					// std::cout << "null int / ";
				}
				// else {
				// 	std::cout << value << " / ";
				// }
				int32_t my_value;
				if (!MyRowTable::materialize_int32(my_row_res, i, j, my_value)) {
					flag = true;
					check++;
					// std::cout << "null int | ";
				}
				// else {
				// 	std::cout << my_value << " | ";
				// }
				if (flag) {
					REQUIRE(check == 2);
				}
				else {
					REQUIRE(my_value == value);
				}
			} else {
				std::string value = MyRowTable::materialize_string(my_row_table, i, j);
				// std::cout << value << " / ";
				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);
				// std::cout << my_value << " | ";
				REQUIRE(my_value == value);
			}
		}
		// std::cout << std::endl;
	}

	std::cout << "test 9 (to columnar + strings) done" << std::endl;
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

	MyRowTable::RowTable my_row_table;
	my_row_table = MyRowTable::my_from_columnar(column_table);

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
				// MyRowTable::materialize_int32(my_row_table, i, j, my_value);

				if (!MyRowTable::materialize_int32(my_row_table, i, j, my_value))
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

				std::string my_value = MyRowTable::materialize_string(my_row_table, i, j);

				REQUIRE(my_value == value);
			}
		}
	}

	std::cout << "test 10 (stress test) done" <<std::endl;
}