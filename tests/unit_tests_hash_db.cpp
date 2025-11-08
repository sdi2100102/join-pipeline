#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <string.h>
#include <algorithm>
#include <random>

#ifdef USE_ROBIN
#include "hash/RobinHash.hpp"
#elif defined(USE_HOPSCOTCH)
#include "hash/HopscotchHash.hpp"
#elif defined(USE_CUCKOO)
#include "hash/CuckooHash.hpp"
#else
#include "hash/STLHash.hpp"
#endif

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
	const std::string csv_path = "tests/test_set.csv";

	// open and read all data lines
	std::ifstream ifs(csv_path);
	REQUIRE(ifs.good());
	std::string line;
	// read header
	REQUIRE(std::getline(ifs, line));

	MyHash<int, std::vector<std::string>> hash_table;
	std::vector<std::pair<int, std::vector<std::string>>> expected;

	while (std::getline(ifs, line))
	{
		if (line.empty())
			continue;
		std::istringstream iss(line);
		std::string field;
		std::vector<std::string> fields;
		while (std::getline(iss, field, ','))
		{
			fields.push_back(field);
		}
		REQUIRE(fields.size() >= 2);
		int key = std::stoi(fields[0]);
		expected.emplace_back(key, fields);
		hash_table.emplace(key, fields);
	}

	// verify all inserted records are present and equal
	for (auto &p : expected)
	{
		int key = p.first;
		auto &fields = p.second;
		auto res = hash_table.find(key);
		REQUIRE(res.second != nullptr);
		REQUIRE(*(res.second) == fields);
	}
}

// helper to load all rows into vector<pair<int, vector<string>>>
static std::vector<std::pair<int, std::vector<std::string>>> load_all_csv_rows(const std::string &csv_path)
{
	std::ifstream ifs(csv_path);
	REQUIRE(ifs.good());
	std::string line;
	REQUIRE(std::getline(ifs, line)); // header
	std::vector<std::pair<int, std::vector<std::string>>> out;
	while (std::getline(ifs, line))
	{
		if (line.empty())
			continue;
		std::istringstream iss(line);
		std::string field;
		std::vector<std::string> fields;
		while (std::getline(iss, field, ','))
			fields.push_back(field);
		REQUIRE(fields.size() >= 2);
		out.emplace_back(std::stoi(fields[0]), fields);
	}
	return out;
}

TEST_CASE("missing key after csv inserts", "[MyHash][csv]")
{
	const auto rows = load_all_csv_rows("tests/test_set.csv");
	MyHash<int, std::vector<std::string>> ht;
	for (auto &p : rows)
		ht.emplace(p.first, p.second);

	// pick an unlikely key not in csv (negative)
	auto res = ht.find(-999999);
	REQUIRE(res.second == nullptr);
}

TEST_CASE("duplicate key insertion", "[MyHash][csv]")
{
	const auto rows = load_all_csv_rows("tests/test_set.csv");
	REQUIRE(rows.size() > 0);
	MyHash<int, std::vector<std::string>> ht;

	auto key = rows.front().first;
	auto first_val = rows.front().second;
	std::vector<std::string> second_val = first_val;
	second_val.push_back("duplicate_marker");

	ht.emplace(key, first_val);
	ht.emplace(key, second_val); // attempt duplicate insert

	auto found = ht.find(key);
	REQUIRE(found.second != nullptr);
	// Accept either stored value
	bool equal_first = (*(found.second) == first_val);
	bool equal_second = (*(found.second) == second_val);
	REQUIRE((equal_first || equal_second));
}

TEST_CASE("pointer stability across bulk inserts", "[MyHash][csv]")
{
	const auto rows = load_all_csv_rows("tests/test_set.csv");
	REQUIRE(rows.size() > 0);
	MyHash<int, std::vector<std::string>> ht;

	// insert csv rows first
	for (auto &p : rows)
		ht.emplace(p.first, p.second);

	// choose a key to monitor
	auto monitor_key = rows.front().first;
	auto before = ht.find(monitor_key);
	REQUIRE(before.second != nullptr);
	auto saved_val = *before.second;

	// bulk insert keys to stress growth
	for (int i = 1000000; i < 1000000 + 10000; ++i)
	{
		ht.emplace(i, std::vector<std::string>{std::to_string(i)});
	}

	// re-find monitored key
	auto after = ht.find(monitor_key);
	REQUIRE(after.second != nullptr);
	// assert content unchanged
	REQUIRE(*(after.second) == saved_val);
}