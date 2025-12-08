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
#include <limits>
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
	namespace views = ranges::views;
	index.num_rows = ref_vector.size();
	auto& column = index.columns.at(col_idx);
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
}

ColumnarIndex ColumnarIndex::from_columnar(const ColumnarTable& table, size_t table_idx) {

	ColumnarIndex index;
	for (auto& column : table.columns)
		index.columns.emplace_back(column.type); // pre-allocate number of columns needed

	namespace views = ranges::views;
	std::vector<DataType> types(table.columns.size());
	std::vector<std::ostringstream> column_logs(table.columns.size()); // TODO: remove debug streams
	size_t page_idx = 0;
	auto task = [&](size_t begin, size_t end) {
		std::vector<value_t> ref_vector(table.num_rows, VALNAN);
		for (size_t col_idx = begin; col_idx < end; ++col_idx) {
			size_t page_idx = 0;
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
					auto num_rows = *reinterpret_cast<uint16_t*>(page);
					if (num_rows == 0xffff) {

						if (row_idx >= table.num_rows)
							throw std::runtime_error("row_idx");
						/* One value (with offset_idx==max) appended to index for large strings. */
						value_fields_t fields = { (uint8_t)table_idx,(uint8_t)col_idx,(uint32_t)page_idx,(uint16_t)(max_offset_idx) };
						ref_vector[row_idx++] = make_varchar(fields);
					}
					else if (num_rows == 0xfffe) {
						break; // No index value created for large string extension page
					}
					else {
						auto  num_non_null = *reinterpret_cast<uint16_t*>(page + 2);
						auto* offset_begin = reinterpret_cast<uint16_t*>(page + 4);
						auto* data_begin = reinterpret_cast<char*>(page + 4 + num_non_null * 2);
						auto* string_begin = data_begin;
						auto* bitmap =
							reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
						uint16_t data_idx = 0;
						for (uint16_t i = 0; i < num_rows; ++i) {
							if (get_index_bitmap(bitmap, i)) {
								if (row_idx >= table.num_rows)
									throw std::runtime_error("row_idx");
								value_fields_t fields = { (uint8_t)table_idx,(uint8_t)col_idx,(uint32_t)page_idx,(uint16_t)data_idx++ };
								ref_vector[row_idx++] = make_varchar(fields);
							}
							else {
								++row_idx;
							}
						}
					}
					break;
				}
				default:
					throw std::runtime_error("Unsupported data type");
				}
				page_idx++;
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


std::string ColumnarIndex::materialize_varchar(const std::vector<ColumnarTable>& inputs, value_t ref) {
	if (ref == VALNAN)
		return "";
	if (!is_varchar(ref))
		throw std::runtime_error("Reference is not varchar");

	value_fields_t fields = resolve_varchar(ref);

	if (fields.table_idx >= inputs.size())
		throw std::runtime_error("Invalid table index");
	const ColumnarTable& table = inputs[fields.table_idx];

	if (fields.column_idx >= table.columns.size())
		throw std::runtime_error("Invalid column index");
	const Column& column = table.columns[fields.column_idx];

	if (fields.page_idx >= column.pages.size())
		throw std::runtime_error("Invalid page index");
	if (!column.pages[fields.page_idx] || !column.pages[fields.page_idx]->data)
		throw std::runtime_error("Null page data");

	std::byte* page = column.pages[fields.page_idx]->data;
	uint16_t offset_idx = fields.offset_idx;
	std::string value;

	auto num_rows = *reinterpret_cast<uint16_t*>(page);
	if (offset_idx == max_offset_idx) {

		if (num_rows != 0xffff)
			throw std::runtime_error("Index value for long string doesn't match page head");

		auto page_idx = fields.page_idx;
		while (1) {
			auto num_chars = *reinterpret_cast<uint16_t*>(page + 2);
			auto* data_begin = reinterpret_cast<char*>(page + 4);
			value.insert(value.end(), data_begin, data_begin + num_chars);
			if (++page_idx >= column.pages.size())
				return value;
			page = column.pages[page_idx]->data;
			auto page_type = *reinterpret_cast<uint16_t*>(page);
			if (page_type != 0xfffe)
				break;
		}
	}
	else {

		if (num_rows == 0xffff || num_rows == 0xfffe)
			throw std::runtime_error("Large string page head in variable-length varchar page");

		auto  num_non_null = *reinterpret_cast<uint16_t*>(page + 2);

		if (offset_idx >= num_non_null)
			throw std::runtime_error("Invalid offset index");

		auto* offset_begin = reinterpret_cast<uint16_t*>(page + 4);
		auto* data_begin = reinterpret_cast<char*>(page + 4 + num_non_null * 2);
		auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);

		auto offset = offset_begin[offset_idx];

		char* string_begin;
		if (offset_idx == 0)
			string_begin = data_begin;
		else
			string_begin = data_begin + offset_begin[offset_idx - 1];

		value = std::string{ string_begin, data_begin + offset };
	}

	return value;
}
