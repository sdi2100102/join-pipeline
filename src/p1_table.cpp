#include "part_1/p1_table.h"
#include "table.h"

bool get_bitmap(const uint8_t *bitmap, uint16_t idx);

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
void handle_varchar(const ColumnarTable &table, std::byte *page, size_t page_idx, size_t &row_idx, size_t &column_idx, std::vector<std::vector<value_t>> &results)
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
		value_t val_str = make_varchar(column_idx, page_idx, 4, num_chars);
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
				value_t val_str = make_varchar(column_idx, page_idx, save_offset, save_size);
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

std::string materialize_string(std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> &row_table, size_t i, size_t j)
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

	const ColumnarTable *col_table = row_table.first[j]; // j is the column for our row-table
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
			data_begin += 4; // fixed offset?
			final_value.insert(final_value.end(), data_begin, data_begin + curr_size);
			size_remains -= curr_size;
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

bool materialize_int32(std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> &row_table, size_t i, size_t j, int32_t &value)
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

// TODO: change return type to Table
std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> my_from_columnar(const ColumnarTable &table)
{
	namespace views = ranges::views;
	std::pair<std::vector<const ColumnarTable*>,std::vector<std::vector<value_t>>> results(std::vector<const ColumnarTable*>(table.columns.size(), &table),std::vector<std::vector<value_t>>(table.num_rows, std::vector<value_t>(table.columns.size(), valt_empty))); // changed (value_t{}) -> (valt_empty) to ensure correct null string handling
	std::vector<DataType> types(table.columns.size());

	for (size_t column_idx = 0; column_idx < table.columns.size(); ++column_idx)
	{
		auto &column = table.columns[column_idx];
		types[column_idx] = column.type;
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
				handle_varchar(table, page, page_idx, row_idx, column_idx, results.second);
				break;
			}
			}
			page_idx++;
		}
	}

	return results;
}

};










// #include <atomic>
// #include <charconv>

// #include <common.h>
// #include <csv_parser.h>
// #include <inner_column.h>
// #include <plan.h>
// #include <table.h>

// #include "value_t.h"

// #if !defined(TEAMOPT_USE_DUCKDB) || defined(TEAMOPT_BUILD_CACHE)
// #include <sys/mman.h>
// #include <sys/stat.h>
// #include <fcntl.h>
// #include <unistd.h>
// #endif

// // struct valt {
// //     size_t temp;
// // };
// // typedef struct valt value_t;

// // creates a value_t item to store givven int32
// // will need page index and offset
// value_t int_to_valt(auto value) {
//     // to be implemented
//     return make_int32(value);
// }

// // creates a value_t item to store givven string
// value_t string_to_valt() {
//     // to be implemented
// }

// // handles (entire page? of) integers and inserts them to row-table
// void handle_int(const ColumnarTable& table, auto* page, size_t& row_idx, size_t& column_idx, std::vector<std::vector<value_t>>& results) {
//     auto num_rows = *reinterpret_cast<uint16_t*>(page);
//     auto* data_begin = reinterpret_cast<int32_t*>(page + 4);
//     auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
//     uint16_t data_idx = 0;
//     for (uint16_t i = 0; i < num_rows; ++i) {
//         if (get_bitmap(bitmap, i)) {
//             auto value = data_begin[data_idx++];
//             if (row_idx >= table.num_rows) {
//                 throw std::runtime_error("row_idx");
//             }
//             // insert value in results[row_idx++][column_idx]
//             value_t val = int_to_valt(value);
//             insert_val(val, row_idx++, column_idx, results);
//         }
//         else {
//             ++row_idx;
//         }
//     }
// }

// // hanldes (entire page? of) strings and inserts them to row-table
// void handle_varchar(const ColumnarTable& table, auto* page, size_t& row_idx, size_t& column_idx, std::vector<std::vector<value_t>>& results) {
//     auto num_rows = *reinterpret_cast<uint16_t*>(page);
//     if (num_rows = 0xffff) { // string overflows
//         auto num_chars = *reinterpret_cast<uint16_t*>(page + 2);
//         auto* data_begin = reinterpret_cast<char*>(page + 4);
//         std::string value{data_begin, data_begin + num_chars};
//         if (row_idx >= table.num_rows) {
//             throw std::runtime_error("row_idx");
//         }
//         value_t val = string_to_valt(value);
//         insert_val(val, row_idx++, column_idx, results); // nope
//     } else if (num_rows == 0xfffe) { // continuation from wrap
//         auto num_chars = *reinterpret_cast<uint16_t*>(page + 2);
//         auto* data_begin = reinterpret_cast<char*>(page + 4);
//         std::visit( // and i am lost again  
//             // this might have some issues
//             [data_begin, num_chars](auto& value) {
//                 using T = std::decay_t<decltype(value)>;
//                 if constexpr (std::is_same_v<T, std::string>) {
//                     value.insert(value.end(), data_begin, data_begin + num_chars);
//                 } else {
//                     throw std::runtime_error("long string page 0xfffe must follows a string");
//                 }
//             },
//             results[row_idx - 1][column_idx]
//         );

//     // for the above two cases, i will keep a string and a row_id, and update the string as i find more 
//     } else {
//         // case where string actually inserts
//         // possibly insert saved string before moving to new ones

//         auto num_non_null = *reinterpret_cast<uint16_t*>(page + 2);
//         auto* offset_begin = reinterpret_cast<uint16_t*>(page + 4);
//         auto* data_begin = reinterpret_cast<char*>(page + 4 + num_non_null * 2);
//         auto* bitmap = reinterpret_cast<uint8_t*>(page + PAGE_SIZE - (num_rows + 7) / 8);
//         uint16_t data_idx = 0;
//         for (uint16_t i = 0; i < num_rows; i++0) {
//             if (get_bitmap(bitmap, i)) {
//                 auto offset= offset_begin[data_idx++];
//                 std::string value{string_begin, data_begin + offset};
//                 string_begin = data_begin + offset;
//                 if (row_idx >= table.num_rows) {
//                     throw std::runtime_error("row_idx");
//                 }
//                 // insert to results[row_idx++][column_idx]
//                 // i suppose we don't get overflow strings here
//             } else {
//                 ++row_idx;
//             }
//         }
//     }
// }

// void insert_val(value_t val, size_t row_idx, size_t column_idx, std::vector<std::vector<value_t>>& results) {
//     results[row_idx][column_idx] = val; // might need a transfer function
//     // results[row_idx][column_idx].emplace<value_t>(std::move(val));
// }

// // create a scan node (row table with value_t logic)
// std::vector<std::vector<value_t>> temp_copy_scan(const ColumnarTable& table, const std::vector<std::tuple<size_t, DataType>>& output_attrs) {
//     namespace views = ranges::views;
    
//     // initialize empty rowtable
//     std::vector<std::vector<value_t>> results(table.num_rows, std::vector<value_t>(output_attrs.size(), value_t{}));

//     std::vector<DataType> types(table.columns.size()); // defines a vector to store the types in each column

//     // lamda function???
//     auto task = [&](size_t begin, size_t end) {
//         size_t col_pap = 0;

//         // traverse columns
//         for (size_t column_idx = begin; column_idx < end; ++column_idx) {
            
//             // take the number of rows within the current column (?)
//             size_t in_col_idx = std::get<0>(output_attrs[column_idx]);

//             auto& column = table.columns[in_col_idx]; //??

//             types[in_col_idx] = column.type;
//             size_t row_idx = 0;

//             // i don't really know c++, just fancy c

//             for (auto* page: column.pages | views::transform([](auto* page) { return page->data; })) {
//                 switch (column.type) {
//                 case DataType::INT32: {
//                     // handle this shit
//                     // possibly in different func?
//                     handle_int(table, page, row_idx, column_idx, results);
//                     break;
//                 }
//                 case DataType::VARCHAR: {
//                     // handle this shit too
//                     handle_varchar(table, page, row_idx, column_idx, results);
//                     break;
//                 }
//                 }
//             }
//         }
//     };
//     filter_tp.run(task, output_attrs.size()); // this handles the execution of "task"
//     return results;
// }

// // TODO: change return type to Table
// std::vector<std::vector<value_t>> temp_from_columnar(const ColumnarTable& table) {
//     namespace views = ranges::views;
//     std::vector<std::vector<value_t>> results(table.num_rows, std::vector<value_t>(table.columns.size(), value_t{}));
//     std::vector<DataType> types(table.columns.size());
//     auto task = [&](size_t begin, size_t end) {
//         for (size_t column_idx = begin; column_idx < end; ++column_idx) {
//             auto& column = table.columns[column_idx];
//             types[column_idx] = column.type;
//             size_t row_idx = 0;
//             for (auto* page: column.pages | views::transform([](auto* page) { return page->data; })) {
//                 switch (column.type) {
//                 case DataType::INT32: {
//                     handle_int(table, page, row_idx, column_idx, results);
//                     break;
//                 }
//                 case DataType::VARCHAR: {
//                     // handle this shit too
//                     handle_varchar(table, page, row_idx, column_idx, results);
//                     break;
//                 }
//                 }
//             }
//         }
//     };
//     filter_tp.run(task, table.columns.size());
//     return results;
// }
