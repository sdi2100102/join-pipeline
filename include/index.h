#pragma once
#include <plan.h>
#include "table.h"  
#include "value.h" 

constexpr size_t INDEX_PAGE_SIZE = 8192; // TODO: CHANGE TO PAGE_SIZE

using Attributes = std::vector<std::tuple<size_t, DataType>>;

struct alignas(8) IndexPage {
	std::byte data[INDEX_PAGE_SIZE];
};

struct IndexColumn {
	DataType type;
	std::vector<IndexPage*> pages;

	IndexColumn(DataType data_type)
		: type(data_type)
		, pages() {
	}

	IndexPage* new_page() {
		auto ret = new IndexPage;
		pages.push_back(ret);
		return ret;
	}
};

struct ColumnarIndex {
	size_t num_rows{ 0 };
	std::vector<IndexColumn> columns;
	ColumnarTable to_columnar(const std::vector<ColumnarTable>& inputs) const;
	static ColumnarIndex from_columnar(const ColumnarTable& table, size_t table_idx);
	static ColumnarIndex from_columnar(const ColumnarTable& table) {
		return from_columnar(table, 0);
	}
	static ColumnarIndex index_scan(const ColumnarTable& table, size_t table_idx, Attributes output_attrs);
	static std::string materialize_varchar(const std::vector<ColumnarTable>& inputs, value_t ref);
	std::vector<value_t> get_row(size_t row_idx) const;  // TODO: remove
};

void emplace_ref_vector(ColumnarIndex& index, const std::vector<value_t>& ref_vector, size_t col_idx); // TODO: remove

