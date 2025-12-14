#pragma once
#include <plan.h>
#include "table.h"  
#include "value.h" 
#include <cstring>

using Attributes = std::vector<std::tuple<size_t, DataType>>;

struct alignas(8) IndexPage {
	std::byte data[PAGE_SIZE];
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

	~IndexColumn() {
		for (auto* page : pages) {
			delete page;
		}
		pages.clear();
	}

	IndexColumn(const IndexColumn& other) : type(other.type) {
		pages.reserve(other.pages.size());
		for (auto* page : other.pages) {
			auto* new_page_ptr = new IndexPage;
			std::memcpy(new_page_ptr, page, sizeof(IndexPage));
			pages.push_back(new_page_ptr);
		}
	}

	IndexColumn(IndexColumn&& other) noexcept 
		: type(other.type), pages(std::move(other.pages)) {
	}

	IndexColumn& operator=(const IndexColumn& other) {
		if (this != &other) {
			for (auto* page : pages) {
				delete page;
			}
			pages.clear();
			type = other.type;
			pages.reserve(other.pages.size());
			for (auto* page : other.pages) {
				auto* new_page_ptr = new IndexPage;
				std::memcpy(new_page_ptr, page, sizeof(IndexPage));
				pages.push_back(new_page_ptr);
			}
		}
		return *this;
	}

	IndexColumn& operator=(IndexColumn&& other) noexcept {
		if (this != &other) {
			for (auto* page : pages) {
				delete page;
			}
			type = other.type;
			pages = std::move(other.pages);
		}
		return *this;
	}
};

struct ColumnarIndex {
	size_t num_rows{ 0 };
	std::vector<IndexColumn> columns;

	ColumnarIndex() = default;

	~ColumnarIndex() {
		columns.clear(); 
	}

	ColumnarIndex(const ColumnarIndex& other) 
		: num_rows(other.num_rows), columns(other.columns) {
	}

	ColumnarIndex(ColumnarIndex&& other) noexcept 
		: num_rows(other.num_rows), columns(std::move(other.columns)) {
	}

	ColumnarIndex& operator=(const ColumnarIndex& other) {
		if (this != &other) {
			num_rows = other.num_rows;
			columns = other.columns;
		}
		return *this;
	}

	ColumnarIndex& operator=(ColumnarIndex&& other) noexcept {
		if (this != &other) {
			num_rows = other.num_rows;
			columns = std::move(other.columns);
		}
		return *this;
	}

	ColumnarTable to_columnar(const std::vector<ColumnarTable>& inputs) const;
	static ColumnarIndex from_columnar(const ColumnarTable& table, size_t table_idx);
	static ColumnarIndex from_columnar(const ColumnarTable& table) {
		return from_columnar(table, 0);
	}
	static ColumnarIndex index_scan(const ColumnarTable& table, size_t table_idx, Attributes output_attrs);
	static std::string materialize_varchar(const std::vector<ColumnarTable>& inputs, value_t ref);
};