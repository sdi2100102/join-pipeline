#include <index.h>
#include <atomic>
#include <charconv>
#include <common.h>
#include <csv_parser.h>
#include <inner_column.h>
#include <plan.h>
#include <table.h>
#include <iostream>
#include <sstream>
#include <variant>
#include "value.h"

#define DEBUG false

bool get_index_bitmap(const uint8_t* bitmap, uint16_t idx) {
	auto byte_idx = idx / 8;
	auto bit = idx % 8;
	return bitmap[byte_idx] & (1u << bit);
}

void set_index_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
	while (bitmap.size() < idx / 8 + 1) {
		bitmap.emplace_back(0);
	}
	auto byte_idx = idx / 8;
	auto bit = idx % 8;
	bitmap[byte_idx] |= (1u << bit);
}

void unset_index_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx) {
	while (bitmap.size() < idx / 8 + 1) {
		bitmap.emplace_back(0);
	}
	auto byte_idx = idx / 8;
	auto bit = idx % 8;
	bitmap[byte_idx] &= ~(1u << bit);
}

void emplace_ref_vector(ColumnarIndex& index, const std::vector<value_t>& ref_vector, size_t col_idx) {
	DataType data_type = is_varchar(ref_vector.at(0)) ? DataType::VARCHAR : DataType::INT32;
	namespace views = ranges::views;
	index.num_rows = ref_vector.size();
	auto& column = index.columns.at(col_idx);
	switch (data_type) {
	case DataType::INT32: {
		uint16_t             num_rows = 0;
		std::vector<value_t> data;
		std::vector<uint8_t> bitmap;
		data.reserve(1024);
		bitmap.reserve(128);
		auto save_page = [&column, &num_rows, &data, &bitmap]() {
			auto* page = column.new_page()->data;
			*reinterpret_cast<uint16_t*>(page) = num_rows;
			*reinterpret_cast<uint16_t*>(page + 2) = static_cast<uint16_t>(data.size());
			memcpy(page + 4, data.data(), data.size() * 8);
			memcpy(page + PAGE_SIZE - bitmap.size(), bitmap.data(), bitmap.size());
			num_rows = 0;
			data.clear();
			bitmap.clear();
			};
		for (auto& value : ref_vector) {
			if (value != VALNAN) {
				if (4 + (data.size() + 1) * 8 + (num_rows / 8 + 1) > PAGE_SIZE) {
					save_page();
				}
				set_index_bitmap(bitmap, num_rows);
				data.emplace_back(value);
				++num_rows;
			}
			else {

				if (4 + (data.size()) * 8 + (num_rows / 8 + 1) > PAGE_SIZE) {
					save_page();
				}
				unset_index_bitmap(bitmap, num_rows);
				++num_rows;
			}
		}
		if (num_rows != 0) {
			save_page();
		}
		break;
	}
	case DataType::VARCHAR: {
		throw std::runtime_error("VARCHAR data type");
	}
	default:
		throw std::runtime_error("Unsupported data type");

	}
}

ColumnarIndex ColumnarIndex::from_columnar(const ColumnarTable& table) {

	ColumnarIndex index;
	for (auto& column : table.columns)
		index.columns.emplace_back(column.type); // pre-allocate number of columns needed

	namespace views = ranges::views;
	std::vector<DataType> types(table.columns.size());
	std::vector<std::ostringstream> column_logs(table.columns.size()); // TODO: remove debug streams
	auto task = [&](size_t begin, size_t end) {
		std::vector<value_t> ref_vector(table.num_rows, VALNAN);
		for (size_t col_idx = begin; col_idx < end; ++col_idx) {
			auto& column = table.columns[col_idx];
			types[col_idx] = column.type;
			size_t row_idx = 0;
			for (auto* page :
				column.pages | views::transform([](auto* page) { return page->data; })) {
				switch (column.type) {
				case DataType::INT32: {
					auto  num_rows = *reinterpret_cast<uint16_t*>(page);
					auto* data_begin = reinterpret_cast<int32_t*>(page + 4);
					auto* bitmap =
						reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
					uint16_t data_idx = 0;
					for (uint16_t i = 0; i < num_rows; ++i) {
						if (get_index_bitmap(bitmap, i)) {
							auto value = data_begin[data_idx++];
							if (row_idx >= table.num_rows) {
								throw std::runtime_error("row_idx");
							}
							ref_vector[row_idx++] = make_int32(value);
							if (DEBUG)
								column_logs[col_idx] << value << '\n';
						}
						else {
							++row_idx;
						}
					}
					break;
				}
				case DataType::VARCHAR: {
					throw std::runtime_error("VARCHAR data type");
				}
				default:
					throw std::runtime_error("Unsupported data type");
				}
			}
			if (DEBUG)
				column_logs[col_idx] << '\n';
			emplace_ref_vector(index, ref_vector, col_idx); // dispatch individual column conversions
			ref_vector.clear();
		}
		};
	filter_tp.run(task, table.columns.size());
	if (DEBUG)
		for (auto& log : column_logs) {
			std::cout << log.str();
		}

	return index;
}

ColumnarTable ColumnarIndex::to_columnar() const {
	ColumnarTable table = {};
	return table;
}