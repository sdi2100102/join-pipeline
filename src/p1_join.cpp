#include <hardware.h>
#include <plan.h>

#include "value_t.h"
#ifdef USE_ROBIN
#include "hash/RobinHash.hpp"
#elif defined(USE_HOPSCOTCH)
#include "hash/HopscotchHash.hpp"
#elif defined(USE_CUCKOO)
#include "hash/CuckooHash.hpp"
#else
#include "hash/STLHash.hpp"
#endif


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
#include <charconv>

#include "part_1/p1_join.h"


namespace MyRowJoin {

    MyRowTable::RowTable execute_impl(const Plan& plan, size_t node_idx);


    void JoinAlgorithm::my_run() {
        // std::cout << "starting join algo" << std::endl;
        namespace views = ranges::views;
        MyHash<int32_t, std::vector<size_t>> hash_table;

        // std::cout << "initialized starting data, going for loop" << std::endl;

        if (build_left) {
            // this for loop inserts all row ids that match a key int32_t one hash table item.
            // it stores one such bucket for every individual int32_t in the left table
            for (auto&& [idx, record]: left.second | views::enumerate) {
                // changes begin here
                value_t val = record[left_col];
                if (is_varchar(val)) {
                    std::cout << "MAJOR ERROR: assumption of int32_t keys was false" << std::endl;
                }
                if (val.bits == VALTNAN.bits) {
                    continue; // ingore nulls
                }
                int32_t key = resolve_int32(val);
                // if (typeid(T) != typeid(int32_t)) {
                //     std::cout << "MAJOR ERROR: assumption of int32_t keys was false" << std::endl;
                // }
                auto itr = hash_table.find(key);
                if (itr == hash_table.end()) {
                    hash_table.emplace(key, std::vector<size_t>(1, idx));
                } else {
                    itr.second->push_back(idx);
                }
            }
            // left table done

            // right table
            for (auto& right_record: right.second) {
                value_t val = right_record[right_col];
                if (is_varchar(val)) {
                    std::cout << "MAJOR ERROR2: assumption of int32_t keys was false" << std::endl;
                }
                if (val.bits == VALTNAN.bits) {
                    continue; // ingore nulls
                }
                int32_t key = resolve_int32(val);
                // std::cout << "looking for key: " << key << std::endl;
                
                auto itr = hash_table.find(key);
                if (itr == hash_table.end()) {
                    // std::cout << "key not found" << std::endl;
                    continue;
                }
                
                for (auto left_idx: *(itr.second)) {
                    auto& left_record = left.second[left_idx];
                    std::vector<value_t> new_record; // row containing coresponding column values
                    for (auto [col_idx, _]: output_attrs) {
                        if (col_idx < left_record.size()) {
                            new_record.emplace_back(left_record[col_idx]);
                            // if (!is_varchar(left_record[col_idx])) {
                            //     int32_t tmp_val = resolve_int32(left_record[col_idx]);
                            //     std::cout << "inserting int32_t: " << tmp_val << ", on column: " << col_idx << std::endl;
                            // }
                        } else {
                            new_record.emplace_back(right_record[col_idx - left_record.size()]);
                            // if (!is_varchar(right_record[col_idx - left_record.size()])) {
                            //     int32_t tmp_val = resolve_int32(right_record[col_idx - left_record.size()]);
                            //     std::cout << "inserting int32_t: " << tmp_val << ", on column: " << col_idx << std::endl;
                            // }
                        }
                        // std::cout << "going for results emplace" << std::endl;
                        
                        // std::cout << "emplaced" << std::endl;
                    }
                    results.second.emplace_back(new_record);
                    // === debug pring begin ===
                    // std::cout << "result row: " ;
                    // for (size_t i = 0; i < output_attrs.size(); i++) {
                    //     value_t val = new_record[i];
                    //     if (is_varchar(val)) {
                    //         std::cout << "string, ";
                    //     }
                    //     else {
                    //         std::cout << resolve_int32(val) << ", ";
                    //     }
                    // }
                    // std::cout << std::endl;
                    // === debug pring end ===
                    // remember to also fill the origin tables
                    // possibly outside this for loop
                }
            }
            // std::cout << "done with right table" << std::endl;
            // right table done

            // i am going to hope for this one
			// fill reference tables
            // std::vector<const ColumnarTable *> temp(output_attrs.size(), NULL);
            // std::cout << "going for ref columns fill" << std::endl; // failes right here, as expected
            results.first.first = std::vector<const ColumnarTable*>(output_attrs.size(), NULL); // ref impl initializes inside the join algo, so i copy
            results.first.second = std::vector<DataType>(output_attrs.size(), DataType::INT32);
            // if (results.second.size() != 0) {
                // auto& left_record = left.second[0]; // hoping left_record is fixed
            size_t res_idx = 0;
            for (auto [col_idx, _]: output_attrs) {
                if (col_idx < left.first.first.size()) {
                    results.first.first[res_idx] = left.first.first[col_idx]; // set column origin table (columnar) pointer [on header]
                    results.first.second[res_idx] = left.first.second[col_idx]; // set column data type [on header]
                } else {
                    results.first.first[res_idx] = right.first.first[col_idx - left.first.first.size()];
                    results.first.second[res_idx] = right.first.second[col_idx - left.first.first.size()];
                }
                res_idx++;
            }
            // }
            // std::cout << "done with pointer header" << std::endl;
            // std::cout << "pointer header is: ";
            // for (size_t i = 0; i < output_attrs.size(); i++) {
            //     std::cout << results.first[i] << ", ";
            // }
            // std::cout << std::endl;
            // std::cout << "ref columns filled" << std::endl;
            
        } // end build_left
        else { // build_right (same as build left, but reverse the pointers) (TODO: change this later to only one copy of the same code)
            // for (size_t i = 0; i < 1; i++) {
            //     std::cout << "from build right: left table type: " << (is_varchar(left.second[0][0]) ? "str" : "int") << std::endl;
            // }
            // for (size_t i = 0; i < 2; i++) {
            //     std::cout << "right table type: " << (is_varchar(right.second[0][i]) ? "str" : "int") << std::endl;
            // }
            
            for (auto&& [idx, record]: right.second | views::enumerate) {
                value_t val = record[right_col];
                if (is_varchar(val)) {
                    std::cout << "MAJOR ERROR: assumption of int32_t keys was false" << std::endl;
                }
                if (val.bits == VALTNAN.bits) {
                    continue; // ingore nulls
                }
                int32_t key = resolve_int32(val);
                auto itr = hash_table.find(key);
                if (itr == hash_table.end()) {
                    hash_table.emplace(key, std::vector<size_t>(1, idx));
                } else {
                    itr.second->push_back(idx);
                }
            }

            for (auto& left_record: left.second) {
                value_t val = left_record[left_col];
                if (is_varchar(val)) {
                    std::cout << "MAJOR ERROR2: assumption of int32_t keys was false" << std::endl;
                }
                if (val.bits == VALTNAN.bits) {
                    continue; // ingore nulls
                }
                int32_t key = resolve_int32(val);
                
                auto itr = hash_table.find(key);
                if (itr == hash_table.end()) {
                    continue;
                }
                
                for (auto right_idx: *(itr.second)) {
                    auto& right_record = right.second[right_idx];
                    std::vector<value_t> new_record;
                    for (auto [col_idx, _]: output_attrs) {
                        if (col_idx < left_record.size()) {
                            new_record.emplace_back(left_record[col_idx]);

                        } else {
                            new_record.emplace_back(right_record[col_idx - left_record.size()]);
                            // std::cout << "index is: " << col_idx - left_record.size() << std::endl;
                            // if (is_varchar(right_record[col_idx - left_record.size()])) {
                            //     std::cout << "str found and inserted" << std::endl;
                            // }
                        }
                    }
                    
                    // std::cout << "result row: " ;
                    // for (size_t i = 0; i < output_attrs.size(); i++) {
                    //     value_t val = new_record[i];
                    //     if (is_varchar(val)) {
                    //         std::cout << "string, ";
                    //     }
                    //     else {
                    //         std::cout << resolve_int32(val) << ", ";
                    //     }
                    // }
                    // std::cout << std::endl;

                    results.second.emplace_back(new_record);
                }
            }

            results.first.first = std::vector<const ColumnarTable*>(output_attrs.size(), NULL); // ref impl initializes inside the join algo, so i copy
            results.first.second = std::vector<DataType>(output_attrs.size(), DataType::INT32);
            // if (results.second.size() != 0) {
                // auto& left_record = left.second[0]; // hoping left_record is fixed
            size_t res_idx = 0;
            for (auto [col_idx, _]: output_attrs) {
                // std::cout << "column index from header filler " << col_idx << std::endl;
                if (col_idx < left.first.first.size()) {
                    results.first.first[res_idx] = left.first.first[col_idx];
                    results.first.second[res_idx] = left.first.second[col_idx];
                } else {
                    results.first.first[res_idx] = right.first.first[col_idx - left.first.first.size()];
                    results.first.second[res_idx] = right.first.second[col_idx - left.first.first.size()];
                }
                // std::cout << "type of column: " << (results.first.second[col_idx] == DataType::INT32 ? "int" : "str") << std::endl;
                res_idx++;
            }
            // }
        }
        // std::cout << "exiting the join algo" << std::endl;
    }

    

    using ExecuteResult = MyRowTable::RowTable;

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
        ExecuteResult results;

        JoinAlgorithm join_algorithm{.build_left = join.build_left,
            .left                                = left,
            .right                               = right,
            .results                             = results,
            .left_col                            = join.left_attr,
            .right_col                           = join.right_attr,
            .output_attrs                        = output_attrs};
        join_algorithm.my_run();
        // if (join.build_left) {
        //     switch (std::get<1>(left_types[join.left_attr])) {
        //     case DataType::INT32:   join_algorithm.run<int32_t>(); break;
        //     case DataType::INT64:   join_algorithm.run<int64_t>(); break;
        //     case DataType::FP64:    join_algorithm.run<double>(); break;
        //     case DataType::VARCHAR: join_algorithm.run<std::string>(); break;
        //     }
        // } else {
        //     switch (std::get<1>(right_types[join.right_attr])) {
        //     case DataType::INT32:   join_algorithm.run<int32_t>(); break;
        //     case DataType::INT64:   join_algorithm.run<int64_t>(); break;
        //     case DataType::FP64:    join_algorithm.run<double>(); break;
        //     case DataType::VARCHAR: join_algorithm.run<std::string>(); break;
        //     }
        // }

        return results;
    }


    ExecuteResult execute_scan(const Plan&               plan,
        const ScanNode&                                  scan,
        const std::vector<std::tuple<size_t, DataType>>& output_attrs) {
        auto                           table_id = scan.base_table_id;
        auto&                          input    = plan.inputs[table_id];
        // return Table::copy_scan(input, output_attrs); // implement copy scan :(
        return MyRowTable::my_copy_scan(input, output_attrs);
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


    // execute func
    ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context) {
        namespace views = ranges::views;
        auto ret        = execute_impl(plan, plan.root);
        auto ret_types  = plan.nodes[plan.root].output_attrs
                    | views::transform([](const auto& v) { return std::get<1>(v); })
                    | ranges::to<std::vector<DataType>>();
        // Table table{std::move(ret), std::move(ret_types)};
        // return table.to_columnar();
        // std::cout << "using my execute" << std::endl;
        return MyRowTable::my_to_columnar(ret); // TODO: check if this is valid without the ret_types
    }
};