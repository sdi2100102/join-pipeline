#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>
#include <string>

#ifdef USE_ROBIN
#include "hash/RobinHash.hpp"
#elif defined(USE_HOPSCOTCH)
#include "hash/HopscotchHash.hpp"
#elif defined(USE_CUCKOO)
#include "hash/CuckooHash.hpp"
#else
#include "hash/STLHash.hpp"
#endif

// Placeholder test case
TEST_CASE("test", "[MyHash]")
{
	MyHash<int, std::string> hash_table;

	hash_table.emplace(15, "hello");

	REQUIRE(*(hash_table.find(15).second) == "hello");
}