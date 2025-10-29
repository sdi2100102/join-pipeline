#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <string.h>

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

TEST_CASE("insert first record from csv", "[MyHash][csv]")
{
	const std::string csv_path = "tests/test_set.csv";


	// open and read first data line
	std::ifstream ifs(csv_path);
	REQUIRE(ifs.good());
	std::string line;
	// read header
	REQUIRE(std::getline(ifs, line));
	// read first record
	REQUIRE(std::getline(ifs, line));

	// split line into fields
	std::vector<std::string> fields;
	std::istringstream iss(line);
	std::string field;
	while (std::getline(iss, field, ','))
	{
		fields.push_back(field);
	}

	REQUIRE(fields.size() >= 2);

	int key = std::stoi(fields[0]);

	// store the entire record (as vector<string>) as the value
	MyHash<int, std::vector<std::string>> hash_table;
	hash_table.emplace(key, fields);

	auto res = hash_table.find(key);
	REQUIRE(res.second != nullptr);
	REQUIRE(*(res.second) == fields);
}

TEST_CASE("insert multiple records from csv", "[MyHash][csv]")
{
	const std::string csv_path = "tests/test_set_multi.csv";

	// open and read all data lines
	std::ifstream ifs(csv_path);
	REQUIRE(ifs.good());
	std::string line;
	// read header
	REQUIRE(std::getline(ifs, line));

	MyHash<int, std::vector<std::string>> hash_table;
	std::vector<std::pair<int, std::vector<std::string>>> expected;

	while (std::getline(ifs, line)) {
		if (line.empty()) continue;
		std::istringstream iss(line);
		std::string field;
		std::vector<std::string> fields;
		while (std::getline(iss, field, ',')) {
			fields.push_back(field);
		}
		REQUIRE(fields.size() >= 2);
		int key = std::stoi(fields[0]);
		expected.emplace_back(key, fields);
		hash_table.emplace(key, fields);
	}

	// verify all inserted records are present and equal
	for (auto &p : expected) {
		int key = p.first;
		auto &fields = p.second;
		auto res = hash_table.find(key);
		REQUIRE(res.second != nullptr);
		REQUIRE(*(res.second) == fields);
	}
}