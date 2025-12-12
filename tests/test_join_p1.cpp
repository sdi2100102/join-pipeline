#include <hardware.h>
#include <plan.h>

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

#include "part_1/p1_join.h"
#include "part_1/p1_table.h"

// NOTE: TestingEnv holds a copy of the ref implementation execute
// mainly to check our own implementation's results against the ref's
namespace TestingEnv {

using ExecuteResult = std::vector<std::vector<Data>>;

ExecuteResult execute_impl(const Plan& plan, size_t node_idx);

struct JoinAlgorithm {
    bool                                             build_left;
    ExecuteResult&                                   left;
    ExecuteResult&                                   right;
    ExecuteResult&                                   results;
    size_t                                           left_col, right_col;
    const std::vector<std::tuple<size_t, DataType>>& output_attrs;

    template <class T>
    auto run() {
        namespace views = ranges::views;
        MyHash<T, std::vector<size_t>> hash_table;
        if (build_left) {
            for (auto&& [idx, record]: left | views::enumerate) {
                std::visit(
                    [&hash_table, idx = idx](const auto& key) {
                        using Tk = std::decay_t<decltype(key)>;
                        if constexpr (std::is_same_v<Tk, T>) {
                            if (auto itr = hash_table.find(key); itr == hash_table.end()) {
                                hash_table.emplace(key, std::vector<size_t>(1, idx));
                            } else {
                                itr.second->push_back(idx);
                            }
                        } else if constexpr (not std::is_same_v<Tk, std::monostate>) {
                            throw std::runtime_error("wrong type of field");
                        }
                    },
                    record[left_col]);
            }
            for (auto& right_record: right) {
                std::visit(
                    [&](const auto& key) {
                        using Tk = std::decay_t<decltype(key)>;
                        if constexpr (std::is_same_v<Tk, T>) {
                            if (auto itr = hash_table.find(key); itr != hash_table.end()) {
                                for (auto left_idx: *(itr.second)) { // DANGER
                                    auto&             left_record = left[left_idx];
                                    std::vector<Data> new_record;
                                    new_record.reserve(output_attrs.size());
                                    for (auto [col_idx, _]: output_attrs) {
                                        if (col_idx < left_record.size()) {
                                            new_record.emplace_back(left_record[col_idx]);
                                        } else {
                                            new_record.emplace_back(
                                                right_record[col_idx - left_record.size()]);
                                        }
                                    }
                                    results.emplace_back(std::move(new_record));
                                }
                            }
                        } else if constexpr (not std::is_same_v<Tk, std::monostate>) {
                            throw std::runtime_error("wrong type of field");
                        }
                    },
                    right_record[right_col]);
            }
        } else {
            for (auto&& [idx, record]: right | views::enumerate) {
                std::visit(
                    [&hash_table, idx = idx](const auto& key) {
                        using Tk = std::decay_t<decltype(key)>;
                        if constexpr (std::is_same_v<Tk, T>) {
                            if (auto itr = hash_table.find(key); itr == hash_table.end()) {
                                hash_table.emplace(key, std::vector<size_t>(1, idx));
                            } else {
                                itr.second->push_back(idx);
                            }
                        } else if constexpr (not std::is_same_v<Tk, std::monostate>) {
                            throw std::runtime_error("wrong type of field");
                        }
                    },
                    record[right_col]);
            }
            for (auto& left_record: left) {
                std::visit(
                    [&](const auto& key) {
                        using Tk = std::decay_t<decltype(key)>;
                        if constexpr (std::is_same_v<Tk, T>) {
                            if (auto itr = hash_table.find(key); itr != hash_table.end()) {
                                for (auto right_idx: *(itr.second)) { // DANGER
                                    auto&             right_record = right[right_idx];
                                    std::vector<Data> new_record;
                                    new_record.reserve(output_attrs.size());
                                    for (auto [col_idx, _]: output_attrs) {
                                        if (col_idx < left_record.size()) {
                                            new_record.emplace_back(left_record[col_idx]);
                                        } else {
                                            new_record.emplace_back(
                                                right_record[col_idx - left_record.size()]);
                                        }
                                    }
                                    results.emplace_back(std::move(new_record));
                                }
                            }
                        } else if constexpr (not std::is_same_v<Tk, std::monostate>) {
                            throw std::runtime_error("wrong type of field");
                        }
                    },
                    left_record[left_col]);
            }
        }
    }
};


ExecuteResult execute_hash_join(const Plan&          plan,
    const JoinNode&                                  join,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {
    auto                           left_idx    = join.left;
    auto                           right_idx   = join.right;
    auto&                          left_node   = plan.nodes[left_idx];
    auto&                          right_node  = plan.nodes[right_idx];
    auto&                          left_types  = left_node.output_attrs;
    auto&                          right_types = right_node.output_attrs;
    auto                           left        = execute_impl(plan, left_idx);
    auto                           right       = execute_impl(plan, right_idx);
    std::vector<std::vector<Data>> results;

    JoinAlgorithm join_algorithm{.build_left = join.build_left,
        .left                                = left,
        .right                               = right,
        .results                             = results,
        .left_col                            = join.left_attr,
        .right_col                           = join.right_attr,
        .output_attrs                        = output_attrs};
    if (join.build_left) {
        switch (std::get<1>(left_types[join.left_attr])) {
        case DataType::INT32:   join_algorithm.run<int32_t>(); break;
        case DataType::INT64:   join_algorithm.run<int64_t>(); break;
        case DataType::FP64:    join_algorithm.run<double>(); break;
        case DataType::VARCHAR: join_algorithm.run<std::string>(); break;
        }
    } else {
        switch (std::get<1>(right_types[join.right_attr])) {
        case DataType::INT32:   join_algorithm.run<int32_t>(); break;
        case DataType::INT64:   join_algorithm.run<int64_t>(); break;
        case DataType::FP64:    join_algorithm.run<double>(); break;
        case DataType::VARCHAR: join_algorithm.run<std::string>(); break;
        }
    }

    return results;
}

ExecuteResult execute_scan(const Plan&               plan,
    const ScanNode&                                  scan,
    const std::vector<std::tuple<size_t, DataType>>& output_attrs) {
    auto                           table_id = scan.base_table_id;
    auto&                          input    = plan.inputs[table_id];
    return Table::copy_scan(input, output_attrs);
}

ExecuteResult execute_impl(const Plan& plan, size_t node_idx) {
    auto& node = plan.nodes[node_idx];
    return std::visit(
        [&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, JoinNode>) {
                return execute_hash_join(plan, value, node.output_attrs);
            } else {
                return execute_scan(plan, value, node.output_attrs);
            }
        },
        node.data);
}

ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context) {
    namespace views = ranges::views;
    auto ret        = execute_impl(plan, plan.root);
    auto ret_types  = plan.nodes[plan.root].output_attrs
                   | views::transform([](const auto& v) { return std::get<1>(v); })
                   | ranges::to<std::vector<DataType>>();
    Table table{std::move(ret), std::move(ret_types)};
    return table.to_columnar();
}

}





TEST_CASE("reference implementation join", "[ref_join]") {
	// std::cout << "sanity check: left join using reference impl" << std::endl;
	// std::cout << "printing rows as: expected value / result value" << std::endl;

	// left table
	const std::string csv_path_t1 = "tests/test_join_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);
	auto row_table_t1 = Table::from_columnar(column_table_t1);

	// right table
	const std::string csv_path_t2 = "tests/test_join_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);
	auto row_table_t2 = Table::from_columnar(column_table_t2);

	// expected result table
	const std::string csv_path_res = "tests/test_join_res.csv";
	std::vector<struct Attribute> attributes_res;
	attributes_res.push_back({DataType::INT32, "col1"});
	attributes_res.push_back({DataType::VARCHAR, "col2"});
	attributes_res.push_back({DataType::INT32, "col3"});
	attributes_res.push_back({DataType::VARCHAR, "col4"});
	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	auto row_table_res = Table::from_columnar(column_table_res);

	// initialize results output_attrs vector
	std::vector<std::tuple<size_t, DataType>>output_attrs;
	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
	output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::VARCHAR)});

	// initialize resutls row_table
	// 3: known number of rows
	std::vector<std::vector<Data>> results;

	// execute join
	TestingEnv::JoinAlgorithm join_struct {.build_left = true,
        .left                                = row_table_t1.table(),
        .right                               = row_table_t2.table(),
        .results                             = results,
        .left_col                            = 0,
        .right_col                           = 0,
        .output_attrs                        = output_attrs};
	
	join_struct.run<int32_t>();

	for (size_t i = 0; i < 3; i++) {
		for (size_t j = 0; j < 4; j++) {
			if (j == 0 || j == 2) {
				int32_t expected = std::get<int32_t>(row_table_res.table()[i][j]);
				// std::cout << expected << " / ";
				int32_t value = std::get<int32_t>(results[i][j]);
				// std::cout << value << " | ";

                REQUIRE(value == expected);
			}
			else {
				std::string expected = std::get<std::string>(row_table_res.table()[i][j]);
				// std::cout << expected << " / ";
				std::string value = std::get<std::string>(results[i][j]);
				// std::cout << value << " | ";

                REQUIRE(value == expected);
			}
		}
		// std::cout << std::endl;
	}

    std::cout << "test 1 done" << std::endl;
}

TEST_CASE("row-store value_t frist join", "[row_join]") {
    // std::cout << std::endl << std::endl;
    // left table
	const std::string csv_path_t1 = "tests/test_join_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);
	MyRowTable::RowTable row_table_t1 = MyRowTable::my_from_columnar(column_table_t1);

    // right table
	const std::string csv_path_t2 = "tests/test_join_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);
	MyRowTable::RowTable row_table_t2 = MyRowTable::my_from_columnar(column_table_t2);

    // expected result table
	const std::string csv_path_res = "tests/test_join_res.csv";
	std::vector<struct Attribute> attributes_res;
	attributes_res.push_back({DataType::INT32, "col1"});
	attributes_res.push_back({DataType::VARCHAR, "col2"});
	attributes_res.push_back({DataType::INT32, "col3"});
	attributes_res.push_back({DataType::VARCHAR, "col4"});
	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(column_table_res);

    // initialize results output_attrs vector
	std::vector<std::tuple<size_t, DataType>>output_attrs;
	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
	output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::VARCHAR)});

	// initialize resutls row_table
	MyRowTable::RowTable results; // i might have to actually initialize this here

    // fill and execute with custom
    MyRowJoin::JoinAlgorithm join_struct {.build_left = true,
        .left                                = row_table_t1,
        .right                               = row_table_t2,
        .results                             = results,
        .left_col                            = 0,
        .right_col                           = 0,
        .output_attrs                        = output_attrs};
    
    // join_struct.my_run<int32_t>();
    join_struct.my_run();


    for (size_t i = 0; i < 3; i++) {
        for (size_t j = 0; j < 4; j++) {
            if (j == 0 || j == 2) {
                int32_t expected;
                MyRowTable::materialize_int32(row_table_res, i, j, expected);
                // std::cout << expected << " / ";

                int32_t value;
                MyRowTable::materialize_int32(results, i, j, value);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
            else {
                std::string expected = MyRowTable::materialize_string(row_table_res, i, j);
                // std::cout << expected << " / ";

                std::string value = MyRowTable::materialize_string(results, i, j);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
        }
        // std::cout << std::endl;
    }
    std::cout << "test 2 done" << std::endl;
}

TEST_CASE("row-store value_t right join", "[row_join]") {
    // std::cout << std::endl << std::endl;
    // left table
	const std::string csv_path_t1 = "tests/test_join_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);
	MyRowTable::RowTable row_table_t1 = MyRowTable::my_from_columnar(column_table_t1);

    // right table
	const std::string csv_path_t2 = "tests/test_join_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);
	MyRowTable::RowTable row_table_t2 = MyRowTable::my_from_columnar(column_table_t2);

    // expected result table
	const std::string csv_path_res = "tests/test_join_res.csv";
	std::vector<struct Attribute> attributes_res;
	attributes_res.push_back({DataType::INT32, "col1"});
	attributes_res.push_back({DataType::VARCHAR, "col2"});
	attributes_res.push_back({DataType::INT32, "col3"});
	attributes_res.push_back({DataType::VARCHAR, "col4"});
	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(column_table_res);

    // initialize results output_attrs vector
	std::vector<std::tuple<size_t, DataType>>output_attrs;
	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
	output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::VARCHAR)});

	// initialize resutls row_table
	MyRowTable::RowTable results; // i might have to actually initialize this here

    // fill and execute with custom
    MyRowJoin::JoinAlgorithm join_struct {.build_left = false,
        .left                                = row_table_t1,
        .right                               = row_table_t2,
        .results                             = results,
        .left_col                            = 0,
        .right_col                           = 0,
        .output_attrs                        = output_attrs};
    
    // join_struct.my_run<int32_t>();
    join_struct.my_run();


    for (size_t i = 0; i < 3; i++) {
        for (size_t j = 0; j < 4; j++) {
            if (j == 0 || j == 2) {
                int32_t expected;
                MyRowTable::materialize_int32(row_table_res, i, j, expected);
                // std::cout << expected << " / ";

                int32_t value;
                MyRowTable::materialize_int32(results, i, j, value);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
            else {
                std::string expected = MyRowTable::materialize_string(row_table_res, i, j);
                // std::cout << expected << " / ";

                std::string value = MyRowTable::materialize_string(results, i, j);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
        }
        // std::cout << std::endl;
    }
    std::cout << "test 3 done" << std::endl;
}


TEST_CASE("ref impl plan testing", "[ref-plan]") {
    // Plan plan;
    // plan.new_scan_node(0, {{0, DataType::INT32}});
    // plan.new_scan_node(1, {{1, DataType::VARCHAR}, {0, DataType::INT32}});
    // plan.new_join_node(true, 0, 1, 0, 1, {{0, DataType::INT32}, {2, DataType::INT32}, {1, DataType::VARCHAR}});
    // using namespace std::string_literals;
    // std::vector<std::vector<Data>> data1{

    // }

    // std::cout << std::endl;

    // left table
	const std::string csv_path_t1 = "tests/test_join_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);

    // right table
	const std::string csv_path_t2 = "tests/test_join_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);

    // expected results table
    const std::string csv_path_res = "tests/test_join_res.csv";
	std::vector<struct Attribute> attributes_res;
	attributes_res.push_back({DataType::INT32, "col1"});
	attributes_res.push_back({DataType::VARCHAR, "col2"});
	attributes_res.push_back({DataType::INT32, "col3"});
	attributes_res.push_back({DataType::VARCHAR, "col4"});
	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	MyRowTable::RowTable expected_table = MyRowTable::my_from_columnar(column_table_res);

    Plan plan;
    plan.new_scan_node(0, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    plan.new_scan_node(1, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    plan.new_join_node(true, 0, 1, 0, 0, {{0, DataType::INT32}, {1, DataType::VARCHAR}, {2, DataType::INT32}, {3, DataType::VARCHAR}});

    plan.inputs.emplace_back(std::move(column_table_t1));
    plan.inputs.emplace_back(std::move(column_table_t2));
    plan.root = 2;

    auto result = TestingEnv::execute(plan, NULL);

    MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(result);

    // std::cout << row_table_res.second.size() << ", " << row_table_res.second[0].size() << std::endl;
    for (size_t i = 0; i < row_table_res.second.size(); i++)
	{
		for (size_t j = 0; j < row_table_res.second[0].size(); j++)
		{
			if (j == 0 || j == 2)
			{
				bool flag = false;
				int check = 0;
				int32_t value;
				if (!MyRowTable::materialize_int32(expected_table, i, j, value)) {
					flag = true;
					check++;
					// std::cout << "null int / ";
				}
				// else {
				// 	std::cout << value << " / ";
				// }
				int32_t my_value;
				if (!MyRowTable::materialize_int32(row_table_res, i, j, my_value)) {
					flag = true;
					check++;
					// std::cout << "null int | ";
				}
				else {
					// std::cout << my_value << " | ";
				}
				if (flag) {
					REQUIRE(check == 2);
				}
				else {
					REQUIRE(my_value == value);
				}
			} else {
				std::string value = MyRowTable::materialize_string(expected_table, i, j);
				// std::cout << value << " / ";
				std::string my_value = MyRowTable::materialize_string(row_table_res, i, j);
				// std::cout << my_value << " | ";
				REQUIRE(my_value == value);
			}
		}
		// std::cout << std::endl;
	}
    std::cout << "test 4 done" << std::endl;
}

TEST_CASE("value_t plan testing", "[valt-plan]") {
    // Plan plan;
    // plan.new_scan_node(0, {{0, DataType::INT32}});
    // plan.new_scan_node(1, {{1, DataType::VARCHAR}, {0, DataType::INT32}});
    // plan.new_join_node(true, 0, 1, 0, 1, {{0, DataType::INT32}, {2, DataType::INT32}, {1, DataType::VARCHAR}});
    // using namespace std::string_literals;
    // std::vector<std::vector<Data>> data1{

    // }

    // std::cout << std::endl;

    // left table
	const std::string csv_path_t1 = "tests/test_join_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);

    // right table
	const std::string csv_path_t2 = "tests/test_join_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);

    // expected results table
    const std::string csv_path_res = "tests/test_join_res.csv";
	std::vector<struct Attribute> attributes_res;
	attributes_res.push_back({DataType::INT32, "col1"});
	attributes_res.push_back({DataType::VARCHAR, "col2"});
	attributes_res.push_back({DataType::INT32, "col3"});
	attributes_res.push_back({DataType::VARCHAR, "col4"});
	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	MyRowTable::RowTable expected_table = MyRowTable::my_from_columnar(column_table_res);

    Plan plan;
    plan.new_scan_node(0, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    plan.new_scan_node(1, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    plan.new_join_node(true, 0, 1, 0, 0, {{0, DataType::INT32}, {1, DataType::VARCHAR}, {2, DataType::INT32}, {3, DataType::VARCHAR}});

    plan.inputs.emplace_back(std::move(column_table_t1));
    plan.inputs.emplace_back(std::move(column_table_t2));
    plan.root = 2;

    // auto result = TestingEnv::execute(plan, NULL);
    auto result = MyRowJoin::execute(plan, NULL);

    MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(result);

    // std::cout << row_table_res.second.size() << ", " << row_table_res.second[0].size() << std::endl;
    for (size_t i = 0; i < row_table_res.second.size(); i++)
	{
		for (size_t j = 0; j < row_table_res.second[0].size(); j++)
		{
			if (j == 0 || j == 2)
			{
				bool flag = false;
				int check = 0;
				int32_t value;
				if (!MyRowTable::materialize_int32(expected_table, i, j, value)) {
					flag = true;
					check++;
					// std::cout << "null int / ";
				}
				// else {
				// 	std::cout << value << " / ";
				// }
				int32_t my_value;
				if (!MyRowTable::materialize_int32(row_table_res, i, j, my_value)) {
					flag = true;
					check++;
					// std::cout << "null int | ";
				}
				else {
					// std::cout << my_value << " | ";
				}
				if (flag) {
					REQUIRE(check == 2);
				}
				else {
					REQUIRE(my_value == value);
				}
			} else {
				std::string value = MyRowTable::materialize_string(expected_table, i, j);
				// std::cout << value << " / ";
				std::string my_value = MyRowTable::materialize_string(row_table_res, i, j);
				// std::cout << my_value << " | ";
				REQUIRE(my_value == value);
			}
		}
		// std::cout << std::endl;
	}
    std::cout << "test 5 done" << std::endl;
}

TEST_CASE("value_t plan testing 2", "[valt-plan]") {
    // std::cout << std::endl;

    // left table
	const std::string csv_path_t1 = "tests/test_join_csvs/test_join_extra_rows_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);

    // right table
	const std::string csv_path_t2 = "tests/test_join_csvs/test_join_extra_rows_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);

    // expected results table
    const std::string csv_path_res = "tests/test_join_csvs/test_join_extra_rows_res.csv";
	std::vector<struct Attribute> attributes_res;
	attributes_res.push_back({DataType::INT32, "col1"});
	attributes_res.push_back({DataType::VARCHAR, "col2"});
	attributes_res.push_back({DataType::INT32, "col3"});
	attributes_res.push_back({DataType::VARCHAR, "col4"});
	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	MyRowTable::RowTable expected_table = MyRowTable::my_from_columnar(column_table_res);

    Plan plan;
    plan.new_scan_node(0, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    plan.new_scan_node(1, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    plan.new_join_node(true, 0, 1, 0, 0, {{0, DataType::INT32}, {1, DataType::VARCHAR}, {2, DataType::INT32}, {3, DataType::VARCHAR}});

    plan.inputs.emplace_back(std::move(column_table_t1));
    plan.inputs.emplace_back(std::move(column_table_t2));
    plan.root = 2;

    // auto result = TestingEnv::execute(plan, NULL);
    auto result = MyRowJoin::execute(plan, NULL);

    MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(result);

    // std::cout << row_table_res.second.size() << ", " << row_table_res.second[0].size() << std::endl;
    for (size_t i = 0; i < row_table_res.second.size(); i++)
	{
		for (size_t j = 0; j < row_table_res.second[0].size(); j++)
		{
			if (j == 0 || j == 2)
			{
				bool flag = false;
				int check = 0;
				int32_t value;
				if (!MyRowTable::materialize_int32(expected_table, i, j, value)) {
					flag = true;
					check++;
					// std::cout << "null int / ";
				}
				else {
					// std::cout << value << " / ";
				}
				int32_t my_value;
				if (!MyRowTable::materialize_int32(row_table_res, i, j, my_value)) {
					flag = true;
					check++;
					// std::cout << "null int | ";
				}
				else {
					// std::cout << my_value << " | ";
				}
				if (flag) {
					REQUIRE(check == 2);
				}
				else {
					REQUIRE(my_value == value);
				}
			} else {
				std::string value = MyRowTable::materialize_string(expected_table, i, j);
				// std::cout << value << " / ";
				std::string my_value = MyRowTable::materialize_string(row_table_res, i, j);
				// std::cout << my_value << " | ";
				REQUIRE(my_value == value);
			}
		}
		// std::cout << std::endl;
	}
    std::cout << "test 6 done" << std::endl;
}

TEST_CASE("value_t struct testing with null", "[valt-struct]") {

    // left table
	const std::string csv_path_t1 = "tests/test_join_csvs/depts/depts_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	attributes_t1.push_back({DataType::INT32, "col3"});
	attributes_t1.push_back({DataType::INT32, "col4"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);

    // right table
	const std::string csv_path_t2 = "tests/test_join_csvs/depts/depts_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);

    // initialize results output_attrs vector
	std::vector<std::tuple<size_t, DataType>>output_attrs;
	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
	output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
    output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::INT32)});
    output_attrs.push_back({std::tuple<size_t, DataType>(4, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(5, DataType::VARCHAR)});

	// initialize resutls row_table
	MyRowTable::RowTable results; // i might have to actually initialize this here
    MyRowTable::RowTable row_table_t1 = MyRowTable::my_from_columnar(column_table_t1);
    MyRowTable::RowTable row_table_t2 = MyRowTable::my_from_columnar(column_table_t2);

    auto row_table_t1_2 = Table::from_columnar(column_table_t1);
    auto row_table_t2_2 = Table::from_columnar(column_table_t2);
    std::vector<std::vector<Data>> results_2;

    TestingEnv::JoinAlgorithm join_struct_2 {.build_left = true,
        .left                                = row_table_t1_2.table(),
        .right                               = row_table_t2_2.table(),
        .results                             = results_2,
        .left_col                            = 3,
        .right_col                           = 0,
        .output_attrs                        = output_attrs};
	
	join_struct_2.run<int32_t>();

    // fill and execute with custom
    MyRowJoin::JoinAlgorithm join_struct {.build_left = true,
        .left                                = row_table_t1,
        .right                               = row_table_t2,
        .results                             = results,
        .left_col                            = 3,
        .right_col                           = 0,
        .output_attrs                        = output_attrs};
    
    // join_struct.my_run<int32_t>();
    join_struct.my_run();


    for (size_t i = 0; i < 5; i++) {
        for (size_t j = 0; j < 6; j++) {
            if (j != 1 && j != 5) {
                int32_t expected = std::get<int32_t>(results_2[i][j]);
                // std::cout << expected << " / ";

                int32_t value;
                MyRowTable::materialize_int32(results, i, j, value);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
            else {
                std::string val;
				std::visit(
					[&](const auto &value)
					{
						using T = std::decay_t<decltype(value)>;
						if constexpr (std::is_same_v<T, std::string>)
						{
							return val.append(std::get<std::string>(results_2[i][j]));
						}
						else
						{
							return val;
						}
					},
				results_2[i][j]);
                std::string expected = val;
                // std::cout << expected << " / ";

                std::string value = MyRowTable::materialize_string(results, i, j);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
        }
        // std::cout << std::endl;
    }
    std::cout << "test 7 done" << std::endl;
}

TEST_CASE("value_t plan testing with null", "[valt-plan]") {

    // left table
	const std::string csv_path_t1 = "tests/test_join_csvs/depts/depts_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	attributes_t1.push_back({DataType::INT32, "col3"});
	attributes_t1.push_back({DataType::INT32, "col4"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);

    // right table
	const std::string csv_path_t2 = "tests/test_join_csvs/depts/depts_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);

    // // expected results table
    // const std::string csv_path_res = "tests/test_join_csvs/depts/depts_res.csv";
	// std::vector<struct Attribute> attributes_res;
	// attributes_res.push_back({DataType::VARCHAR, "col1"});
	// attributes_res.push_back({DataType::INT32, "col2"});
	// attributes_res.push_back({DataType::VARCHAR, "col3"});
	// ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	// MyRowTable::RowTable expected_table = MyRowTable::my_from_columnar(column_table_res);


    // initialize results output_attrs vector
	std::vector<std::tuple<size_t, DataType>>output_attrs;
	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
	output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
    output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::INT32)});
    output_attrs.push_back({std::tuple<size_t, DataType>(4, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(5, DataType::VARCHAR)});


    Plan plan;
    plan.new_scan_node(0, {{0, DataType::INT32}, {1, DataType::VARCHAR}, {2, DataType::INT32}, {3, DataType::INT32}});
    plan.new_scan_node(1, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    // NOTE: i was unable to exclude columns here
    plan.new_join_node(true, 0, 1, 3, 0, {{0, DataType::INT32}, {1, DataType::VARCHAR}, {2, DataType::INT32}, {3, DataType::INT32}, {4, DataType::INT32}, {5, DataType::VARCHAR}});

    plan.inputs.emplace_back(std::move(column_table_t1));
    plan.inputs.emplace_back(std::move(column_table_t2));
    plan.root = 2;

    auto result = MyRowJoin::execute(plan, NULL);
    auto result_2 = TestingEnv::execute(plan, NULL);

    MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(result);
    MyRowTable::RowTable row_table_res_2 = MyRowTable::my_from_columnar(result_2);

    for (size_t i = 0; i < 5; i++) {
        for (size_t j = 0; j < 6; j++) {
            if (j != 1 && j != 5) {
                int32_t expected;
                MyRowTable::materialize_int32(row_table_res_2, i, j, expected);
                // std::cout << expected << " / ";

                int32_t value;
                MyRowTable::materialize_int32(row_table_res, i, j, value);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
            else {
                std::string expected = MyRowTable::materialize_string(row_table_res_2, i, j);
                // std::cout << expected << " / ";

                std::string value = MyRowTable::materialize_string(row_table_res, i, j);
                // std::cout << value << " | ";
                REQUIRE(value == expected);
            }
        }
        // std::cout << std::endl;
    }

    std::cout << "test 8 done" << std::endl;
}

TEST_CASE("value_t plan testing with null key", "[valt-plan]") {

    // left table
	const std::string csv_path_t1 = "tests/test_join_csvs/null_key/null_key_t1.csv";
	std::vector<struct Attribute> attributes_t1;
	attributes_t1.push_back({DataType::INT32, "col1"});
	attributes_t1.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);

    // right table
	const std::string csv_path_t2 = "tests/test_join_csvs/null_key/null_key_t2.csv";
	std::vector<struct Attribute> attributes_t2;
	attributes_t2.push_back({DataType::INT32, "col1"});
	attributes_t2.push_back({DataType::VARCHAR, "col2"});
	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);

    // // expected results table
    // const std::string csv_path_res = "tests/test_join_csvs/depts/depts_res.csv";
	// std::vector<struct Attribute> attributes_res;
	// attributes_res.push_back({DataType::VARCHAR, "col1"});
	// attributes_res.push_back({DataType::INT32, "col2"});
	// attributes_res.push_back({DataType::VARCHAR, "col3"});
	// ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
	// MyRowTable::RowTable expected_table = MyRowTable::my_from_columnar(column_table_res);


    // initialize results output_attrs vector
	std::vector<std::tuple<size_t, DataType>>output_attrs;
	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
    output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
	output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::VARCHAR)});


    Plan plan;
    plan.new_scan_node(0, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    plan.new_scan_node(1, {{0, DataType::INT32}, {1, DataType::VARCHAR}});
    // NOTE: i was unable to exclude columns here
    plan.new_join_node(true, 0, 1, 0, 0, {{0, DataType::INT32}, {1, DataType::VARCHAR}, {2, DataType::INT32}, {3, DataType::VARCHAR}});

    plan.inputs.emplace_back(std::move(column_table_t1));
    plan.inputs.emplace_back(std::move(column_table_t2));
    plan.root = 2;

    auto result = MyRowJoin::execute(plan, NULL);
    auto result_2 = TestingEnv::execute(plan, NULL);

    MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(result);
    MyRowTable::RowTable row_table_res_2 = MyRowTable::my_from_columnar(result_2);

    for (size_t i = 0; i < row_table_res.second.size(); i++) {
        for (size_t j = 0; j < row_table_res.second[0].size(); j++) {
            if (j != 1 && j != 3) {
                bool flag = false;
                int check = 0;
                int32_t expected;
                if (!MyRowTable::materialize_int32(row_table_res_2, i, j, expected)) {
                    flag = true;
                    check++;
                    std::cout << "null int / ";
                }
                else {
                    std::cout << expected << " / ";
                }

                int32_t value;
                if (!MyRowTable::materialize_int32(row_table_res, i, j, value)) {
                    flag = true;
                    check++;
                    std::cout << "null int | ";
                }
                else {
                    std::cout << value << " | ";
                }
                // if (!flag) {
                //     REQUIRE(value == expected);
                // } else {
                //     REQUIRE(check == 2);
                // }
            }
            else {
                std::string expected = MyRowTable::materialize_string(row_table_res_2, i, j);
                std::cout << expected << " / ";

                std::string value = MyRowTable::materialize_string(row_table_res, i, j);
                std::cout << value << " | ";
                // REQUIRE(value == expected);
            }
        }
        std::cout << std::endl;
    }

    std::cout << "test 9 done" << std::endl;
}

// // TODO: figure out the below (outer) joins
// TEST_CASE("reference implementation uneven left join", "[ref_join]") {
// 	std::cout << "sanity check: left join using reference impl" << std::endl;
// 	std::cout << "printing rows as: expected value / result value" << std::endl;

// 	// left table
// 	const std::string csv_path_t1 = "tests/test_join_csvs/test_join_t3.csv";
// 	std::vector<struct Attribute> attributes_t1;
// 	attributes_t1.push_back({DataType::INT32, "col1"});
// 	attributes_t1.push_back({DataType::VARCHAR, "col2"});
// 	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);
// 	auto row_table_t1 = Table::from_columnar(column_table_t1);

// 	// right table
// 	const std::string csv_path_t2 = "tests/test_join_t2.csv";
// 	std::vector<struct Attribute> attributes_t2;
// 	attributes_t2.push_back({DataType::INT32, "col1"});
// 	attributes_t2.push_back({DataType::VARCHAR, "col2"});
// 	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);
// 	auto row_table_t2 = Table::from_columnar(column_table_t2);

// 	// expected result table
// 	const std::string csv_path_res = "tests/test_join_csvs/test_join_left_uneven_res.csv";
// 	std::vector<struct Attribute> attributes_res;
// 	attributes_res.push_back({DataType::INT32, "col1"});
// 	attributes_res.push_back({DataType::VARCHAR, "col2"});
// 	attributes_res.push_back({DataType::INT32, "col3"});
// 	attributes_res.push_back({DataType::VARCHAR, "col4"});
// 	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
// 	auto row_table_res = Table::from_columnar(column_table_res);

// 	// initialize results output_attrs vector
// 	std::vector<std::tuple<size_t, DataType>>output_attrs;
// 	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
// 	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
// 	output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
// 	output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::VARCHAR)});

// 	// initialize resutls row_table
// 	// 3: known number of rows
// 	std::vector<std::vector<Data>> results;

// 	// execute join
// 	TestingEnv::JoinAlgorithm join_struct {.build_left = true,
//         .left                                = row_table_t1.table(),
//         .right                               = row_table_t2.table(),
//         .results                             = results,
//         .left_col                            = 0,
//         .right_col                           = 0,
//         .output_attrs                        = output_attrs};
	
// 	join_struct.run<int32_t>();

// 	for (size_t i = 0; i < 4; i++) {
// 		for (size_t j = 0; j < 4; j++) {
// 			if (j == 0 || j == 2) {
// 				int32_t expected = std::get<int32_t>(row_table_res.table()[i][j]);
// 				std::cout << expected << " / ";
// 				int32_t value = std::get<int32_t>(results[i][j]);
// 				std::cout << value << " | ";

//                 REQUIRE(value == expected);
// 			}
// 			else {
// 				std::string expected = std::get<std::string>(row_table_res.table()[i][j]);
// 				std::cout << expected << " / ";
// 				std::string value = std::get<std::string>(results[i][j]);
// 				std::cout << value << " | ";

//                 REQUIRE(value == expected);
// 			}
// 		}
// 		std::cout << std::endl;
// 	}
	
// }

// TEST_CASE("row-store uneven left join", "[row_join]") {
//     std::cout << std::endl << std::endl;
//     // left table
// 	const std::string csv_path_t1 = "tests/test_join_csvs/test_join_t3.csv";
// 	std::vector<struct Attribute> attributes_t1;
// 	attributes_t1.push_back({DataType::INT32, "col1"});
// 	attributes_t1.push_back({DataType::VARCHAR, "col2"});
// 	ColumnarTable column_table_t1 = Table::from_csv(attributes_t1, csv_path_t1, NULL);
// 	MyRowTable::RowTable row_table_t1 = MyRowTable::my_from_columnar(column_table_t1);

//     // right table
// 	const std::string csv_path_t2 = "tests/test_join_t2.csv";
// 	std::vector<struct Attribute> attributes_t2;
// 	attributes_t2.push_back({DataType::INT32, "col1"});
// 	attributes_t2.push_back({DataType::VARCHAR, "col2"});
// 	ColumnarTable column_table_t2 = Table::from_csv(attributes_t2, csv_path_t2, NULL);
// 	MyRowTable::RowTable row_table_t2 = MyRowTable::my_from_columnar(column_table_t2);

//     // expected result table
// 	const std::string csv_path_res = "tests/test_join_csvs/test_join_left_uneven_res.csv";
// 	std::vector<struct Attribute> attributes_res;
// 	attributes_res.push_back({DataType::INT32, "col1"});
// 	attributes_res.push_back({DataType::VARCHAR, "col2"});
// 	attributes_res.push_back({DataType::INT32, "col3"});
// 	attributes_res.push_back({DataType::VARCHAR, "col4"});
// 	ColumnarTable column_table_res = Table::from_csv(attributes_res, csv_path_res, NULL);
// 	MyRowTable::RowTable row_table_res = MyRowTable::my_from_columnar(column_table_res);

//     // initialize results output_attrs vector
// 	std::vector<std::tuple<size_t, DataType>>output_attrs;
// 	output_attrs.push_back({std::tuple<size_t, DataType>(0, DataType::INT32)});
// 	output_attrs.push_back({std::tuple<size_t, DataType>(1, DataType::VARCHAR)});
// 	output_attrs.push_back({std::tuple<size_t, DataType>(2, DataType::INT32)});
// 	output_attrs.push_back({std::tuple<size_t, DataType>(3, DataType::VARCHAR)});

// 	// initialize resutls row_table
// 	MyRowTable::RowTable results; // i might have to actually initialize this here

//     // fill and execute with custom
//     MyRowJoin::JoinAlgorithm join_struct {.build_left = true,
//         .left                                = row_table_t1,
//         .right                               = row_table_t2,
//         .results                             = results,
//         .left_col                            = 0,
//         .right_col                           = 0,
//         .output_attrs                        = output_attrs};
    
//     // join_struct.my_run<int32_t>();
//     join_struct.my_run();


//     for (size_t i = 0; i < 4; i++) {
//         for (size_t j = 0; j < 4; j++) {
//             if (j == 0 || j == 2) {
//                 int32_t expected;
//                 MyRowTable::materialize_int32(row_table_res, i, j, expected);
//                 std::cout << expected << " / ";

//                 int32_t value;
//                 MyRowTable::materialize_int32(results, i, j, value);
//                 std::cout << value << " | ";
//             }
//             else {
//                 std::string expected = MyRowTable::materialize_string(row_table_res, i, j);
//                 std::cout << expected << " / ";

//                 std::string value = MyRowTable::materialize_string(results, i, j);
//                 std::cout << value << " | ";
//             }
//         }
//         std::cout << std::endl;
//     }
// }