# pragma once

#include <string>
#include <vector>
#include <plan.h>
#include "value_t.h"

namespace MyRowTable {
    using RowTable = std::pair<std::pair<std::vector<const ColumnarTable*>,std::vector<DataType>>,std::vector<std::vector<value_t>>>;
    
    RowTable my_from_columnar(const ColumnarTable &table);
    RowTable my_copy_scan(const ColumnarTable &table, const std::vector<std::tuple<size_t, DataType>>& output_attrs);
    ColumnarTable my_to_columnar(RowTable &row_table);
    
    ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context);
    
    std::string materialize_string(RowTable &row_table, size_t i, size_t j);
    bool materialize_int32(RowTable &row_table, size_t i, size_t j, int32_t &value);
}