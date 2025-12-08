# pragma once

#include <string>
#include <vector>
#include <plan.h>
#include "value_t.h"

namespace MyRowTable {
    using RowTable = std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>>;
    
    RowTable my_from_columnar(const ColumnarTable &table);
    ColumnarTable my_to_columnar(RowTable &row_table);
    
    std::string materialize_string(RowTable &row_table, size_t i, size_t j);
    bool materialize_int32(RowTable &row_table, size_t i, size_t j, int32_t &value);
}