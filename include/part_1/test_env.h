# pragma once

#include <string>
#include <vector>
#include <plan.h>

namespace TestingEnv {
    using ExecuteResult = std::vector<std::vector<Data>>;

    ColumnarTable execute(const Plan& plan, [[maybe_unused]] void* context);

    struct JoinAlgorithm {
        bool                                             build_left;
        ExecuteResult&                                   left;
        ExecuteResult&                                   right;
        ExecuteResult&                                   results;
        size_t                                           left_col, right_col;
        const std::vector<std::tuple<size_t, DataType>>& output_attrs;

        template <class T> void run();
    };

}