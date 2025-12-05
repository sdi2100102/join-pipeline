#include <catch2/catch_test_macros.hpp>
#include <iostream>
#include "value.h"

bool operator==(const value_fields_t& lhs, const value_fields_t& rhs) {
	return lhs.table_idx == rhs.table_idx &&
		   lhs.column_idx == rhs.column_idx &&
		   lhs.page_idx == rhs.page_idx &&
		   lhs.offset_idx == rhs.offset_idx;
}

TEST_CASE("Test value_t for varchar", "[value]") {
	value_fields_t fields = {4,24,12,5};
	value_t v = make_varchar(fields);
	value_fields_t resolved_fields = resolve_varchar(v);
	REQUIRE(fields==resolved_fields);
	REQUIRE(is_varchar(v));
}

TEST_CASE("Test value_t for varchar (max values)", "[value]") {
	value_fields_t fields = {255, 255, 4294967295, 35767};
	value_t v = make_varchar(fields);
	value_fields_t resolved_fields = resolve_varchar(v);
	REQUIRE(fields==resolved_fields);
	REQUIRE(is_varchar(v));
}

TEST_CASE("Test value_t for int32", "[value]")
{
	int32_t x = 45;
	value_t v = make_int32(x);
	int32_t resolved_x = resolve_int32(v);
	REQUIRE(x == resolved_x);
	REQUIRE(!is_varchar(v));
}

TEST_CASE("Test value_t for int32 (max value)", "[value]")
{
	int32_t x = INT32_MAX;
	value_t v = make_int32(x);
	int32_t resolved_x = resolve_int32(v);
	REQUIRE(x == resolved_x);
	REQUIRE(!is_varchar(v));
}