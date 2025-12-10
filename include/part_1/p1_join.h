# pragma once

#include "part_1/p1_table.h"

namespace MyRowJoin {
    using ExecuteResult = MyRowTable::RowTable;

    ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context);

    // TODO: hide JoinAlgorithm struct inside the namespace,
    // and expose only functions that use it internally
    struct JoinAlgorithm {
        bool build_left;
        ExecuteResult &left;
        ExecuteResult &right;
        ExecuteResult &results;
        size_t left_col, right_col;
        const std::vector<std::tuple<size_t, DataType>> &output_attrs;

        void my_run(); // TODO: check if it's ok to remove the template here
    };
}