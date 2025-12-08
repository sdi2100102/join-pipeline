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


// // === temp copy ===
// bool get_bitmap(const uint8_t *bitmap, uint16_t idx);

// // credit to efthymi for this one
// std::vector<struct Attribute>
// infer_attributes_from_csv(const std::string& csv_path) {
//     std::ifstream file(csv_path);
//     if (!file.is_open()) {
//         throw std::runtime_error("Could not open CSV file: " + csv_path);
//     }

//     std::string header_line;
//     std::getline(file, header_line);

//     std::vector<std::string> column_names;
//     std::istringstream header_stream(header_line);
//     std::string column_name;
//     while (std::getline(header_stream, column_name, ',')) {
//         column_names.push_back(column_name);
//     }

//     std::vector<DataType> inferred_types(column_names.size(), DataType::INT32);

//     // Read a sample of rows to infer types
//     std::string data_line;
//     int sample_rows = 0;
//     while (std::getline(file, data_line) && sample_rows < 10) {
//         std::istringstream data_stream(data_line);
//         std::string value;
//         size_t col_idx = 0;

//         while (std::getline(data_stream, value, ',') &&
//             col_idx < column_names.size()) {
//             // If already marked as VARCHAR, skip
//             if (inferred_types[col_idx] == DataType::VARCHAR) {
//                 col_idx++;
//                 continue;
//             }

//             // Try to parse as int32
//             int32_t int_val;
//             auto [ptr, ec] =
//                 std::from_chars(value.data(), value.data() + value.size(), int_val);

//             // If parsing fails or doesn't consume entire value, it's a VARCHAR
//             if (ec != std::errc() || ptr != value.data() + value.size()) {
//                 inferred_types[col_idx] = DataType::VARCHAR;
//             }

//             col_idx++;
//         }
//         sample_rows++;
//     }

//     // Build attributes vector
//     std::vector<struct Attribute> attributes;
//     for (size_t i = 0; i < column_names.size(); i++) {
//         attributes.push_back({ inferred_types[i], column_names[i] });
//     }

//     return attributes;
// }

// value_t int_to_valt(int32_t value)
// {
// 	// to be implemented
// 	// std::cout << "VALUE:" << value << std::endl;
// 	return make_int32(value);
// }

// void insert_val(value_t val, size_t row_idx, size_t column_idx, std::vector<std::vector<value_t>> &results)
// {
// 	results[row_idx][column_idx] = val; // might need a transfer function
// 										// results[row_idx][column_idx].emplace<value_t>(std::move(val));
// }

// // handles (entire page? of) integers and inserts them to row-table
// void handle_int(const ColumnarTable &table, std::byte *page, size_t &row_idx, size_t &column_idx, std::vector<std::vector<value_t>> &results)
// {
// 	auto num_rows = *reinterpret_cast<uint16_t *>(page);
// 	auto *data_begin = reinterpret_cast<int32_t *>(page + 4);
// 	auto *bitmap = reinterpret_cast<uint8_t *>(page + PAGE_SIZE - (num_rows + 7) / 8);
// 	uint16_t data_idx = 0;
// 	for (uint16_t i = 0; i < num_rows; ++i)
// 	{
// 		if (get_bitmap(bitmap, i))
// 		{
// 			auto value = data_begin[data_idx++];
// 			if (row_idx >= table.num_rows)
// 			{
// 				throw std::runtime_error("row_idx");
// 			}
// 			// insert value in results[row_idx++][column_idx]
// 			value_t val = int_to_valt(value);
// 			insert_val(val, row_idx++, column_idx, results);
// 		}
// 		else
// 		{
// 			insert_val(VALTNAN, row_idx, column_idx, results);
// 			++row_idx;
// 		}
// 	}
// }

// // ++++ FROM HERE ++++

// // change to something faster / less wastefull
// void update_value_t_varchar(value_t &v, uint16_t size)
// {
// 	uint8_t column_idx;
// 	uint32_t page_idx;
// 	uint16_t page_offset;
// 	uint16_t string_size;

// 	resolve_varchar(v, column_idx, page_idx, page_offset, string_size);
// 	string_size += size;
// 	v = make_varchar(column_idx, page_idx, page_offset, string_size);
// }

// // note: one idea: initialize table to null strings (similar to variant)
// // hanldes (entire page? of) strings and inserts them to row-table
// void handle_varchar(const ColumnarTable &table, std::byte *page, size_t page_idx, size_t &row_idx, size_t &column_idx, std::vector<std::vector<value_t>> &results)
// {
// 	// std::cout << "varchar handler start" << std::endl;
// 	auto num_rows = *reinterpret_cast<uint16_t *>(page);
// 	// std::cout << "num_rows: " << num_rows << std::endl;
// 	if (num_rows == 0xffff)
// 	{ // string overflows
// 		auto num_chars = *reinterpret_cast<uint16_t *>(page + 2);
// 		auto *data_begin = reinterpret_cast<char *>(page + 4);
// 		std::string value{data_begin, data_begin + num_chars};
// 		if (row_idx >= table.num_rows)
// 		{
// 			throw std::runtime_error("row_idx");
// 		}
// 		// NEW IDEA: insert value_t with current info
// 		value_t val_str = make_varchar(column_idx, page_idx, 4, num_chars);
// 		results[row_idx++][column_idx] = val_str;
// 	}
// 	else if (num_rows == 0xfffe)
// 	{ // continuation from wrap
// 		auto num_chars = *reinterpret_cast<uint16_t *>(page + 2);
// 		auto *data_begin = reinterpret_cast<char *>(page + 4);
// 		value_t str_val = results[row_idx - 1][column_idx];
// 		// check and error
// 		// update value_t
// 		update_value_t_varchar(str_val, num_chars);
// 		// NOTE: now i am working with value_t modification. Why? I was afraid that passing a parameter string would break with threads
// 		results[row_idx - 1][column_idx] = str_val;
// 	}
// 	else
// 	{
// 		auto num_non_null = *reinterpret_cast<uint16_t *>(page + 2);
// 		auto *offset_begin = reinterpret_cast<uint16_t *>(page + 4);
// 		auto *data_begin = reinterpret_cast<char *>(page + 4 + num_non_null * 2);
// 		auto *string_begin = data_begin;
// 		auto *bitmap = reinterpret_cast<uint8_t *>(page + PAGE_SIZE - (num_rows + 7) / 8);
// 		uint16_t data_idx = 0;
// 		uint16_t save_offset;
// 		uint16_t save_size;
// 		for (uint16_t i = 0; i < num_rows; i++)
// 		{
// 			if (get_bitmap(bitmap, i))
// 			{
// 				auto offset = offset_begin[data_idx++];
// 				std::string value{string_begin, data_begin + offset};
// 				save_offset = string_begin - (char *)page;
// 				save_size = (data_begin + offset) - string_begin;
// 				string_begin = data_begin + offset;
// 				if (row_idx >= table.num_rows)
// 				{
// 					throw std::runtime_error("row_idx");
// 				}
// 				// insert to results[row_idx++][column_idx]
// 				// i suppose we don't get overflow strings here
// 				value_t val_str = make_varchar(column_idx, page_idx, save_offset, save_size);
// 				results[row_idx++][column_idx] = val_str;
// 				// convert
// 				// insert it
// 			}
// 			else
// 			{
// 				++row_idx;
// 			}
// 		}
// 	}
// }

// // ++++ TO HERE ++++
// // ++++ conversion func ++++
// std::string materialize_string(std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> &row_table, size_t i, size_t j)
// {
// 	// retrieve value_t
// 	value_t val = row_table.second[i][j];

// 	uint8_t column_idx;
// 	uint32_t page_idx;
// 	uint16_t page_offset;
// 	uint16_t string_size;

// 	// retrieve string location data from value_t
// 	resolve_varchar(val, column_idx, page_idx, page_offset, string_size);

// 	if (string_size == 0)
// 	{
// 		std::string empty = "";
// 		return empty;
// 	}

// 	const ColumnarTable *col_table = row_table.first[column_idx];
// 	auto &column = col_table->columns[column_idx];
// 	// TODO: check types?

// 	// TODO: Handle case of multiple pages per string // done? further testing (works for 2 pages) (works for 3 pages as well)
// 	// docs say 8192 - 7 = 8185
// 	// testing says the page holds 8188
// 	if (string_size > 8185)
// 	{

// 		uint16_t size_remains = string_size;
// 		uint16_t curr_size;
// 		uint32_t curr_page = page_idx;
// 		std::string final_value;
// 		while (size_remains > 0)
// 		{
// 			curr_size = 8188;
// 			if (size_remains < curr_size)
// 			{
// 				curr_size = size_remains;
// 			}
// 			auto *page = column.pages[curr_page];
// 			auto *data_begin = reinterpret_cast<char *>(page);
// 			data_begin += 4; // fixed offset?
// 			final_value.insert(final_value.end(), data_begin, data_begin + curr_size);
// 			size_remains -= curr_size;
// 		}
// 		return final_value;
// 	}
// 	else
// 	{
// 		auto *page = column.pages[page_idx];

// 		// materialize the string
// 		auto *data_begin = reinterpret_cast<char *>(page);
// 		data_begin += page_offset;
// 		std::string final_value{data_begin, data_begin + string_size};

// 		// return the string
// 		return final_value;
// 	}
// }

// bool materialize_int32(std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> &row_table, size_t i, size_t j, int32_t &value)
// {
// 	value_t val = row_table.second[i][j];
// 	if (val.bits == VALTNAN.bits)
// 	{
// 		return false;
// 	}
// 	value = resolve_int32(val);
// 	return true;
// }
// // ++++ conversion done ++++

// // explicit empty string value_t, instead of empty value_t (value_t{})
// value_t valt_empty = make_varchar(0, 0, 0, 0);

// // TODO: change return type to Table
// std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> my_from_columnar(const ColumnarTable &table)
// {
// 	namespace views = ranges::views;
// 	std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> results(std::vector<const ColumnarTable*>(table.num_rows, &table),std::vector<std::vector<value_t>>(table.num_rows, std::vector<value_t>(table.columns.size(), valt_empty))); // changed (value_t{}) -> (valt_empty) to ensure correct null string handling
// 	std::vector<DataType> types(table.columns.size());

// 	for (size_t column_idx = 0; column_idx < table.columns.size(); ++column_idx)
// 	{
// 		auto &column = table.columns[column_idx];
// 		types[column_idx] = column.type;
// 		size_t row_idx = 0;
// 		size_t page_idx = 0;
// 		for (auto *page : column.pages | views::transform([](auto *page)
// 														  { return page->data; }))
// 		{
// 			switch (column.type)
// 			{
// 			case DataType::INT32:
// 			{
// 				handle_int(table, page, row_idx, column_idx, results.second);
// 				break;
// 			}
// 			case DataType::VARCHAR:
// 			{
// 				// handle this shit too
// 				// std::cout << "calling varchar handler" << std::endl;
// 				handle_varchar(table, page, page_idx, row_idx, column_idx, results.second);
// 				break;
// 			}
// 			}
// 			page_idx++;
// 		}
// 	}

// 	return results;
// }

// using RowTable = std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>>;


// // === temp copy end ===




namespace MyRowJoin {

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
                int32_t key = resolve_int32(val);
                
                auto itr = hash_table.find(key);
                if (itr == hash_table.end()) {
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
            // right table done

            // i am going to hope for this one
			// fill reference tables
            // std::vector<const ColumnarTable *> temp(output_attrs.size(), NULL);
            // std::cout << "going for ref columns fill" << std::endl; // failes right here, as expected
            results.first = std::vector<const ColumnarTable*>(output_attrs.size(), NULL); // ref impl initializes inside the join algo, so i copy
			auto& left_record = left.second[0]; // hoping left_record is fixed
            for (auto [col_idx, _]: output_attrs) {
                if (col_idx < left_record.size()) {
                    results.first[col_idx] = left.first[col_idx];
                } else {
                    results.first[col_idx] = right.first[col_idx - left_record.size()];
                }
            }
            // std::cout << "pointer header is: ";
            // for (size_t i = 0; i < output_attrs.size(); i++) {
            //     std::cout << results.first[i] << ", ";
            // }
            // std::cout << std::endl;
            // std::cout << "ref columns filled" << std::endl;
            
        } // end build_left
        else { // build_right (same as build left, but reverse the pointers) (TODO: change this later to only one copy of the same code)
            for (auto&& [idx, record]: right.second | views::enumerate) {
                value_t val = record[right_col];
                if (is_varchar(val)) {
                    std::cout << "MAJOR ERROR: assumption of int32_t keys was false" << std::endl;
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
                int32_t key = resolve_int32(val);
                
                auto itr = hash_table.find(key);
                if (itr == hash_table.end()) {
                    continue;
                }
                
                for (auto right_idx: *(itr.second)) {
                    auto& right_record = right.second[right_idx];
                    std::vector<value_t> new_record;
                    for (auto [col_idx, _]: output_attrs) {
                        if (col_idx < right_record.size()) {
                            new_record.emplace_back(left_record[col_idx]);
                        } else {
                            new_record.emplace_back(right_record[col_idx - left_record.size()]);
                        }
                    }
                    results.second.emplace_back(new_record);
                }
            }

            results.first = std::vector<const ColumnarTable*>(output_attrs.size(), NULL); // ref impl initializes inside the join algo, so i copy
			auto& left_record = left.second[0]; // hoping left_record is fixed
            for (auto [col_idx, _]: output_attrs) {
                if (col_idx < left_record.size()) {
                    results.first[col_idx] = left.first[col_idx];
                } else {
                    results.first[col_idx] = right.first[col_idx - left_record.size()];
                }
            }
        }
    }


// // TODO: check how tables are initialized before calling
// struct JoinAlgorithm  {
//     // === objects start ===
//     bool build_left;
//     ExecuteResult &left;
//     ExecuteResult &right;
//     ExecuteResult &results;
//     size_t left_col, right_col;
//     const std::vector<std::tuple<size_t, DataType>> &output_attrs;
//     // === objects end ===

//     // === modified func start ===
//     template <class T>
//     auto my_run() {
//         namespace views = ranges::views;
//         MyHash<T, std::vector<size_t>> hash_table;

//         if (build_left) {
//             // this for loop inserts all row ids that match a key int32_t one hash table item.
//             // it stores one such bucket for every individual int32_t in the left table
//             for (auto&& [idx, record]: left.second | views::enumerate) {
//                 // changes begin here
//                 value_t val = record[left_col];
//                 if (is_varchar(val)) {
//                     std::cout << "MAJOR ERROR: assumption of int32_t keys was false" << std::cout;
//                 }
//                 int32_t key = resolve_int32(val);
//                 // if (typeid(T) != typeid(int32_t)) {
//                 //     std::cout << "MAJOR ERROR: assumption of int32_t keys was false" << std::endl;
//                 // }
//                 auto itr = hash_table.find(key);
//                 if (itr == hash_table.end()) {
//                     hash_table.emplace(key, std::vector<size_t>(1, idx));
//                 } else {
//                     itr.second->push_back(idx);
//                 }
//             }
//             // left table done

//             // right table
//             for (auto& right_record: right.second) {
//                 value_t val = right_record[right_col];
//                 if (is_varchar(val)) {
//                     std::cout << "MAJOR ERROR2: assumption of int32_t keys was false" << std::cout;
//                 }
//                 int32_t key = resolve_int32(val);
                
//                 auto itr = hash_table.find(key);
//                 if (itr == hash_table.end()) {
//                     continue;
//                 }
                
//                 for (auto left_idx: *(itr.second)) {
//                     auto& left_record = left.second[left_idx];
//                     std::vector<value_t> new_record; // row containing coresponding column values
//                     for (auto [col_idx, _]: output_attrs) {
//                         if (col_idx < left_record.size()) {
//                             new_record.emplace_back(left_record[col_idx]);
//                         } else {
//                             new_record.emplace_back(right_record[col_idx - left_record.size()]);
//                         }
//                         results.second.emplace_back(new_record);
//                     }
//                     // remember to also fill the origin tables
//                     // possibly outside this for loop
//                 }
//             }
//             // right table done

//             // i am going to hope for this one
// 			// fill reference tables
//             // std::vector<const ColumnarTable *> temp(output_attrs.size(), NULL);
// 			auto& left_record = left.second[0]; // hoping left_record is fixed
//             for (auto [col_idx, _]: output_attrs) {
//                 if (col_idx < left_record.size()) {
//                     results.first[col_idx] = left.first[col_idx];
//                 } else {
//                     results.first[col_idx] = right.first[col_idx - left_record.size()];
//                 }
//             }
            
//         } // end build_left
//     }

//     // ===  modified func end  ===


//     // // === funcs start ===
//     // template <class T>
//     // auto run() {
//     //     namespace views = ranges::views;
//     //     MyHash<T, std::vector<size_t>> hash_table;

//     //     // ---> build left <---
//     //     if (build_left) {
//     //         // left table 
//     //         // ???
//     //         // takes all values in specified(?) column of left table and stores them in the hash table
//     //         // seems to store them as: (key: variant type (record[left_col]), value: auto created idx)
//     //         for (auto&& [idx, record]: left | views::enumerate) { // creates easy auto indexing
//     //             // function for variants:
//     //             std::visit(
//     //                 [&hash_table, idx = idx](const auto& key) { // NOTE: are keys only int32? if so, it gets much easier
//     //                     using Tk = std::decay_t<decltype(key)>;
//     //                     if constexpr (std::is_same_v<Tk, T>) {
//     //                         if (auto itr = hash_table.find(key); itr ==  hash_table.end()) { // get the key's value from hash table, and check if it does not exist in one statement
//     //                             hash_table.emplace(key, std::vector<size_t>(1, idx));        // if it does not exist, insert it (on a vector)
//     //                         } else {
//     //                             itr.second->push_back(idx);                                  // if it exists, update the vector with a second value
//     //                         }
//     //                     } else if constexpr (not std::is_same_v<Tk, std::monostate>) {       // if key does not match any known type, check for null
//     //                         throw std::runtime_error("wrong type of field");
//     //                     }
//     //                 },
//     //             record[left_col]);
//     //         }

//     //         // right table
//     //         // iterates all rows
//     //         // checks specified column
//     //         for (auto& right_record: right) {
//     //             // (variant)visitor for specified colum in current row
//     //             std::visit(
//     //                 [&](const auto& key) {
//     //                     using Tk = std::decay_t<decltype(key)>;
//     //                     if constexpr (std::is_same_v<Tk, T>) { // if valid value
//     //                         // find key in hash table, or skip if it does not exist
//     //                         if (auto itr = hash_table.find(key); itr != hash_table.end()) {
//     //                             // if right table's curr key exists in hash table
//     //                             // for each of left table's ids stored in the coresponding hash table vector
//     //                             for (auto left_idx: *(itr.second)) { 
//     //                                 auto& left_record = left[left_idx]; // retrieve the record (row) from left table once again
//     //                                 std::vector<Data> new_record; // create the new record (row) to be stored (data is the column for the specific row)
//     //                                 new_record.reserve(output_attrs.size());
//     //                                 for (auto [col_idx, _]: output_attrs) {  // for each column that will be in the row
//     //                                     if (col_idx < left_record.size()) {  // prioritize left table first? 
//     //                                         new_record.emplace_back(left_record[col_idx]); // insert in newly created row, the column in the current row from left table
//     //                                     } else {
//     //                                         new_record.emplace_back(right_record[col_idx - left_record.size()]);
//     //                                     }
//     //                                 }
//     //                                 results.emplace_back(std::move(new_record));
//     //                             }
//     //                         }
//     //                     } else if constexpr (not std::is_same_v<Tk, std::monostate>) {
//     //                         throw std::runtime_error("wrong type of field");
//     //                     }
//     //                 },
//     //             right_record[right_col])
//     //         }

//     //     } // end build_left check


//     // }
// };

};