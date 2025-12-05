// #include <hardware.h>
// #include <plan.h>
// #include <table.h>
// #include "value_t.h"
// #ifdef USE_ROBIN
// #include "hash/RobinHash.hpp"
// #elif defined(USE_HOPSCOTCH)
// #include "hash/HopscotchHash.hpp"
// #elif defined(USE_CUCKOO)
// #include "hash/CuckooHash.hpp"
// #else
// #include "hash/STLHash.hpp"
// #endif


// using ExecuteResult = std::vector<std::vector<value_t>>;

// struct JoinAlgorithm  {
//     // === objects start ===
//     bool build_left;
//     ExecuteResult &left;
//     ExecuteResult &right;
//     ExecuteResult &results;
//     size_t left_col, right_col;
//     const std::vector<std::tuple<size_t, DataType>> &output_attrs;
//     // === objects end ===

//     // === funcs start ===
//     template <class T>
//     auto run() {
//         namespace views = ranges::views;
//         MyHash<T, std::vector<size_t>> hash_table;

//         // ---> build left <---
//         if (build_left) {
//             // left table 
//             // ???
//             // takes all values in specified(?) column of left table and stores them in the hash table
//             // seems to store them as: (key: variant type (record[left_col]), value: auto created idx)
//             for (auto&& [idx, record]: left | views::enumerate) { // creates easy auto indexing
//                 // function for variants:
//                 std::visit(
//                     [&hash_table, idx = idx](const auto& key) {
//                         using Tk = std::decay_t<decltype(key)>;
//                         if constexpr (std::is_same_v<Tk, T>) {
//                             if (auto itr = hash_table.find(key); itr ==  hash_table.end()) { // get the key's value from hash table, and check if it does not exist in one statement
//                                 hash_table.emplace(key, std::vector<size_t>(1, idx));        // if it does not exist, insert it (on a vector)
//                             } else {
//                                 itr.second->push_back(idx);                                  // if it exists, update the vector with a second value
//                             }
//                         } else if constexpr (not std::is_same_v<Tk, std::monostate>) {       // if key does not match any known type, check for null
//                             throw std::runtime_error("wrong type of field");
//                         }
//                     },
//                 record[left_col]);
//             }

//             // right table
//             // iterates all rows
//             // checks specified column
//             for (auto& right_record: right) {
//                 // (variant)visitor for specified colum in current row
//                 std::visit(
//                     [&](const auto& key) {
//                         using Tk = std::decay_t<decltype(key)>;
//                         if constexpr (std::is_same_v<Tk, T>) { // if valid value
//                             // find key in hash table, or skip if it does not exist
//                             if (auto itr = hash_table.find(key); itr != hash_table.end()) {
//                                 // if right table's curr key exists in hash table
//                                 // for each of left table's ids stored in the coresponding hash table vector
//                                 for (auto left_idx: *(itr.second)) { 
//                                     auto& left_record = left[left_idx]; // retrieve the record (row) from left table once again
//                                     std::vector<Data> new_record; // create the new record (row) to be stored (data is the column for the specific row)
//                                     new_record.reserve(output_attrs.size());
//                                     for (auto [col_idx, _]: output_attrs) {  // for each column that will be in the row
//                                         if (col_idx < left_record.size()) {  // prioritize left table first? 
//                                             new_record.emplace_back(left_record[col_idx]); // insert in newly created row, the column in the current row from left table
//                                         } else {
//                                             new_record.emplace_back(right_record[col_idx - left_record.size()]);
//                                         }
//                                     }
//                                     results.emplace_back(std::move(new_record));
//                                 }
//                             }
//                         } else if constexpr (not std::is_same_v<Tk, std::monostate>) {
//                             throw std::runtime_error("wrong type of field");
//                         }
//                     },
//                 right_record[right_col])
//             }

//         } // end build_left check


//     }
// };