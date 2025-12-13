#include "part_1/p1_table.h"
#include "table.h"

#include <iostream>

bool get_bitmap(const uint8_t *bitmap, uint16_t idx);
void set_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx);
void unset_bitmap(std::vector<uint8_t>& bitmap, uint16_t idx);

namespace MyRowTable {


value_t int_to_valt(int32_t value)
{
    return make_int32(value);
}

void insert_val(value_t val, size_t row_idx, size_t column_idx, std::vector<std::vector<value_t>> &results)
{
    results[row_idx][column_idx] = val;
}

// handles (entire page? of) integers and inserts them to row-table
void handle_int(const ColumnarTable &table, std::byte *page, size_t &row_idx, size_t &column_idx, std::vector<std::vector<value_t>> &results)
{
    auto num_rows = *reinterpret_cast<uint16_t *>(page);
    auto *data_begin = reinterpret_cast<int32_t *>(page + 4);
    auto *bitmap = reinterpret_cast<uint8_t *>(page + PAGE_SIZE - (num_rows + 7) / 8);
    uint16_t data_idx = 0;
    for (uint16_t i = 0; i < num_rows; ++i)
    {
        if (get_bitmap(bitmap, i))
        {
            auto value = data_begin[data_idx++];
            if (row_idx >= table.num_rows)
            {
                throw std::runtime_error("row_idx");
            }
            // insert value in results[row_idx++][column_idx]
            value_t val = int_to_valt(value);
            insert_val(val, row_idx++, column_idx, results);
        }
        else
        {
            insert_val(VALTNAN, row_idx, column_idx, results);
            ++row_idx;
        }
    }
}


void update_value_t_varchar(value_t &v, uint16_t size)
{
	uint8_t column_idx;
	uint32_t page_idx;
	uint16_t page_offset;
	uint16_t string_size;

	resolve_varchar(v, column_idx, page_idx, page_offset, string_size);
	string_size += size;
	v = make_varchar(column_idx, page_idx, page_offset, string_size);
}

// note: one idea: initialize table to null strings (similar to variant)
// hanldes (entire page? of) strings and inserts them to row-table
void handle_varchar(const ColumnarTable &table, std::byte *page, size_t page_idx, size_t &row_idx, size_t &column_idx, size_t &val_t_col_idx, std::vector<std::vector<value_t>> &results)
{
	// std::cout << "varchar handler start" << std::endl;
	auto num_rows = *reinterpret_cast<uint16_t *>(page);
	// std::cout << "num_rows: " << num_rows << std::endl;
	if (num_rows == 0xffff)
	{ // string overflows
		auto num_chars = *reinterpret_cast<uint16_t *>(page + 2);
		auto *data_begin = reinterpret_cast<char *>(page + 4);
		std::string value{data_begin, data_begin + num_chars};
		if (row_idx >= table.num_rows)
		{
			throw std::runtime_error("row_idx");
		}
		// NEW IDEA: insert value_t with current info
		value_t val_str = make_varchar(val_t_col_idx, page_idx, 4, num_chars);
		results[row_idx++][column_idx] = val_str;
	}
	else if (num_rows == 0xfffe)
	{ // continuation from wrap
		auto num_chars = *reinterpret_cast<uint16_t *>(page + 2);
		auto *data_begin = reinterpret_cast<char *>(page + 4);
		value_t str_val = results[row_idx - 1][column_idx];
		// check and error
		// update value_t
		update_value_t_varchar(str_val, num_chars);
		// NOTE: now i am working with value_t modification. Why? I was afraid that passing a parameter string would break with threads
		results[row_idx - 1][column_idx] = str_val;
	}
	else
	{
		auto num_non_null = *reinterpret_cast<uint16_t *>(page + 2);
		auto *offset_begin = reinterpret_cast<uint16_t *>(page + 4);
		auto *data_begin = reinterpret_cast<char *>(page + 4 + num_non_null * 2);
		auto *string_begin = data_begin;
		auto *bitmap = reinterpret_cast<uint8_t *>(page + PAGE_SIZE - (num_rows + 7) / 8);
		uint16_t data_idx = 0;
		uint16_t save_offset;
		uint16_t save_size;
		for (uint16_t i = 0; i < num_rows; i++)
		{
			if (get_bitmap(bitmap, i))
			{
				auto offset = offset_begin[data_idx++];
				std::string value{string_begin, data_begin + offset};
				save_offset = string_begin - (char *)page;
				save_size = (data_begin + offset) - string_begin;
				string_begin = data_begin + offset;
				if (row_idx >= table.num_rows)
				{
					throw std::runtime_error("row_idx");
				}
				// insert to results[row_idx++][column_idx]
				// i suppose we don't get overflow strings here
				value_t val_str = make_varchar(val_t_col_idx, page_idx, save_offset, save_size);
				results[row_idx++][column_idx] = val_str;
				// convert
				// insert it
			}
			else
			{
				++row_idx;
			}
		}
	}
}

std::string materialize_string(RowTable &row_table, size_t i, size_t j)
{
	// retrieve value_t
	value_t val = row_table.second[i][j];

	uint8_t column_idx;
	uint32_t page_idx;
	uint16_t page_offset;
	uint16_t string_size;

	// retrieve string location data from value_t
	resolve_varchar(val, column_idx, page_idx, page_offset, string_size);

	if (string_size == 0)
	{
		std::string empty = "";
		return empty;
	}

	const ColumnarTable *col_table = row_table.first.first[j]; // j is the column for our row-table
	auto &column = col_table->columns[column_idx]; // column_idx is for the ref (original) columnar table
	// TODO: check types?

	// std::cout << "materializing string from table: " << col_table << ", for row, column: " << i << ", " << j << std::endl;

	// TODO: Handle case of multiple pages per string // done? further testing (works for 2 pages) (works for 3 pages as well)
	// docs say 8192 - 7 = 8185
	// testing says the page holds 8188
	if (string_size > 8185)
	{

		uint16_t size_remains = string_size;
		uint16_t curr_size;
		uint32_t curr_page = page_idx;
		std::string final_value;
		while (size_remains > 0)
		{
			curr_size = 8188;
			if (size_remains < curr_size)
			{
				curr_size = size_remains;
			}
			auto *page = column.pages[curr_page];
			auto *data_begin = reinterpret_cast<char *>(page);
			auto num_chars = *reinterpret_cast<uint16_t *>(page + 2);
			data_begin += 4; // fixed offset?
			final_value.insert(final_value.end(), data_begin, data_begin + curr_size);
			size_remains -= curr_size;
			curr_page += 1;
		}
		// std::cout << final_value << std::endl;
		// exit;
		return final_value;
	}
	else
	{
		auto *page = column.pages[page_idx];

		// materialize the string
		auto *data_begin = reinterpret_cast<char *>(page);
		data_begin += page_offset;
		std::string final_value{data_begin, data_begin + string_size};

		// return the string
		return final_value;
	}
}

bool materialize_int32(RowTable &row_table, size_t i, size_t j, int32_t &value)
{
	value_t val = row_table.second[i][j];
	if (val.bits == VALTNAN.bits)
	{
		return false;
	}
	value = resolve_int32(val);
	return true;
}

// explicit empty string value_t, instead of empty value_t (value_t{})
value_t valt_empty = make_varchar(0, 0, 0, 0);

RowTable my_from_columnar(const ColumnarTable &table)
{
	namespace views = ranges::views;
	std::pair<std::vector<const ColumnarTable*>,std::vector<DataType>> header (std::vector<const ColumnarTable*>(table.columns.size(), &table), std::vector<DataType>(table.columns.size(), DataType::INT32)); // row table header holds pointers to the source columnar, and data types for each column
	RowTable results(header, std::vector<std::vector<value_t>>(table.num_rows, std::vector<value_t>(table.columns.size(), valt_empty))); // changed (value_t{}) -> (valt_empty) to ensure correct null string handling
	std::vector<DataType> types(table.columns.size());

	for (size_t column_idx = 0; column_idx < table.columns.size(); ++column_idx)
	{
		auto &column = table.columns[column_idx];
		types[column_idx] = column.type;
		results.first.second[column_idx] = column.type;
		size_t row_idx = 0;
		size_t page_idx = 0;
		for (auto *page : column.pages | views::transform([](auto *page)
														  { return page->data; }))
		{
			switch (column.type)
			{
			case DataType::INT32:
			{
				handle_int(table, page, row_idx, column_idx, results.second);
				break;
			}
			case DataType::VARCHAR:
			{
				// handle this shit too
				// std::cout << "calling varchar handler" << std::endl;
				handle_varchar(table, page, page_idx, row_idx, column_idx, column_idx, results.second);
				break;
			}
			}
			page_idx++;
		}
	}

	return results;
}

RowTable my_copy_scan(const ColumnarTable &table, const std::vector<std::tuple<size_t, DataType>>& output_attrs) {
	namespace views = ranges::views;
	std::pair<std::vector<const ColumnarTable*>,std::vector<DataType>> header (std::vector<const ColumnarTable*>(output_attrs.size(), &table), std::vector<DataType>(output_attrs.size(), DataType::INT32));
	RowTable results(header, std::vector<std::vector<value_t>>(table.num_rows, std::vector<value_t>(output_attrs.size(), valt_empty))); // changed (value_t{}) -> (valt_empty) to ensure correct null string handling
	std::vector<DataType> types(table.columns.size());
	
	for (size_t column_idx = 0; column_idx < output_attrs.size(); ++column_idx) {
		size_t in_col_idx = std::get<0>(output_attrs[column_idx]);
		auto& column = table.columns[in_col_idx];
		types[in_col_idx] = column.type;
		results.first.second[column_idx] = column.type;
		size_t row_idx = 0;
		size_t page_idx = 0;
		// std::cout << "on column: " << column_idx << ", column idx: " << in_col_idx << ", type: " << (column.type == DataType::INT32 ? "int" : (column.type == DataType::VARCHAR ? "string" : "unknown")) << std::endl;
		for (auto *page : column.pages | views::transform([](auto *page)
														  { return page->data; })) {
			switch(column.type) {
			case DataType::INT32 : {
				handle_int(table, page, row_idx, column_idx, results.second);
				break;
			}
			case DataType::VARCHAR: {
				handle_varchar(table, page, page_idx, row_idx, column_idx, in_col_idx, results.second);
				break;
			}
			}
			page_idx++;
		}
	}

	// std::cout << "my copy scan types: ";
	// for (size_t column_idx = 0; column_idx < results.first.second.size(); column_idx++) {
	// 	std::cout << (results.first.second[column_idx] == DataType::INT32 ? "int" : "str") << " | ";
	// }
	// std::cout << std::endl;
	return results;
}

std::string materialize_string_internal(RowTable &row_table, size_t j, value_t val) {
	uint8_t column_idx;
	uint32_t page_idx;
	uint16_t page_offset;
	uint16_t string_size;

	resolve_varchar(val, column_idx, page_idx, page_offset, string_size);

	if (string_size == 0)
	{
		std::string empty = "";
		return empty;
	}
	
	const ColumnarTable *col_table = row_table.first.first[j];
	auto &column = col_table->columns[column_idx];

	if (string_size > 8185)
	{

		uint16_t size_remains = string_size;
		uint16_t curr_size;
		uint32_t curr_page = page_idx;
		std::string final_value;
		while (size_remains > 0)
		{
			curr_size = 8188;
			if (size_remains < curr_size)
			{
				curr_size = size_remains;
			}
			auto *page = column.pages[curr_page];
			auto *data_begin = reinterpret_cast<char *>(page);
			data_begin += 4; // fixed offset?
			final_value.insert(final_value.end(), data_begin, data_begin + curr_size);
			size_remains -= curr_size;
			curr_page += 1;
		}
		return final_value;
	}
	else
	{
		auto *page = column.pages[page_idx];

		// materialize the string
		auto *data_begin = reinterpret_cast<char *>(page);
		data_begin += page_offset;
		std::string final_value{data_begin, data_begin + string_size};

		// return the string
		return final_value;
	}
}

ColumnarTable my_to_columnar(RowTable &row_table) {
	ColumnarTable ret;
	ret.num_rows = row_table.second.size(); // number of rows
	// std::cout << "number of rows: " << ret.num_rows << std::endl;
	namespace views = ranges::views;
	// for (auto [col_idx, data_type]: )
	if (ret.num_rows == 0) {
		for (size_t i = 0; i < row_table.first.second.size(); i++) {
			ret.columns.emplace_back(row_table.first.second[i]);
		}
		return ret;
	}
	// std::vector<value_t> types = row_table.second[0];
	std::vector<DataType> types = row_table.first.second;
	for (auto [col_idx, val]: types | views::enumerate) {
		// std::cout << "id: " << col_idx << ", type: " << (val == DataType::VARCHAR ? "varchar" : "int32") << std::endl;
		// bool type = is_varchar(val);
		// ret.columns.emplace_back((type ? DataType::VARCHAR : DataType::INT32));
		ret.columns.emplace_back(val);
		auto& column = ret.columns.back();
		if (val == DataType::INT32) {
		// case: // int32
			// ret.columns.emplace_back(DataType::INT32);
			// auto& column = ret.columns.back();

			uint16_t num_rows = 0;
			std::vector<int32_t> data;
			std::vector<uint8_t> bitmap;
			data.reserve(2048);
			bitmap.reserve(256);
			auto save_page = [&column, &num_rows, &data, &bitmap]() {
				auto* page = column.new_page()->data;
				*reinterpret_cast<uint16_t*>(page) = num_rows;
				*reinterpret_cast<uint16_t*>(page + 2) = static_cast<uint16_t>(data.size());
				memcpy(page + 4, data.data(), data.size() * 4);
				memcpy(page + PAGE_SIZE - bitmap.size(), bitmap.data(), bitmap.size());
				num_rows = 0;
				data.clear();
				bitmap.clear();
			};
			for (auto& record: row_table.second) {
				value_t& value = record[col_idx]; // no auto here
				// type check?
				if (value.bits == VALTNAN.bits) { // null int
					if (4 + (data.size()) * 4 + (num_rows / 8 + 1) > PAGE_SIZE) {
						save_page();
					}
					unset_bitmap(bitmap, num_rows);
					++num_rows;
				} else {
					if (4 + (data.size() + 1) * 4 + (num_rows / 8 + 1) > PAGE_SIZE) {
						save_page();
					}
					set_bitmap(bitmap, num_rows);
					data.emplace_back(resolve_int32(value));
					++num_rows;
				}
			}
			if (num_rows != 0) {
				save_page();
			}
		// break;
		} else {
		// case: // varchar
			// ret.columns.emplace_back(DataType::VARCHAR);
			// auto& column = ret.columns.back();
			uint16_t num_rows = 0;
			std::vector<char> data;
			std::vector<uint16_t> offsets;
			std::vector<uint8_t> bitmap;
			data.reserve(8192);
			offsets.reserve(4096);
			bitmap.reserve(512);
			auto save_long_string = [&column](std::string_view data) {
				size_t offset = 0;
				auto first_page = true;
				while (offset < data.size()) {
					auto* page = column.new_page()->data;
					if (first_page) {
						*reinterpret_cast<uint16_t*>(page) = 0xffff;
						first_page = false;
					} else {
						*reinterpret_cast<uint16_t*>(page) = 0xfffe;
					}
					auto page_data_len = std::min(data.size() - offset, PAGE_SIZE - 4);
					*reinterpret_cast<uint16_t*>(page + 2) = page_data_len;
					memcpy(page + 4, data.data() + offset, page_data_len);
					offset += page_data_len;
				}
			};
			auto save_page = [&column, &num_rows, &data, &offsets, &bitmap]() {
				auto* page = column.new_page()->data;
				*reinterpret_cast<uint16_t*>(page) = num_rows;
				*reinterpret_cast<uint16_t*>(page + 2) = static_cast<uint16_t>(offsets.size());
				memcpy(page + 4, offsets.data(), offsets.size() * 2);
				memcpy(page + 4 + offsets.size() * 2, data.data(), data.size());
				memcpy(page + PAGE_SIZE - bitmap.size(), bitmap.data(), bitmap.size());
				num_rows = 0;
				data.clear();
				offsets.clear();
				bitmap.clear();
			};
			for (auto& record: row_table.second) {
				value_t& val = record[col_idx];
				std::string value = materialize_string_internal(row_table, col_idx, val);
				if (value == "") { // null string
					if (4 + offsets.size() * 2 + data.size() + (num_rows / 8  + 1) > PAGE_SIZE) {
						save_page();
					}
					unset_bitmap(bitmap, num_rows);
					++num_rows;
				} else {
					if (value.size() > PAGE_SIZE - 7) {
						if (num_rows > 0) {
							save_page();
						}
						save_long_string(value);
					} else {
						if (4 + (offsets.size() + 1) * 2 + (data.size() + value.size()) + (num_rows / 8 + 1) > PAGE_SIZE) {
							save_page();
						}
						set_bitmap(bitmap, num_rows);
						data.insert(data.end(), value.begin(), value.end());
						offsets.emplace_back(data.size());
						++num_rows;
					}
				}

			}
			if (num_rows != 0) {
				save_page();
			}

		// break;
		}
	}
	return ret;
}


};
