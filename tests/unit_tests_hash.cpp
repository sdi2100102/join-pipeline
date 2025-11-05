#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#ifdef USE_ROBIN
#include "hash/RobinHash.hpp"
#elif defined(USE_HOPSCOTCH)
#include "hash/HopscotchHash.hpp"
#elif defined(USE_CUCKOO)
#include "hash/CuckooHash.hpp"
#else
#include "hash/STLHash.hpp"
#endif

TEST_CASE( "insert integers", "[MyHash][colisions]")
{
	size_t entries = 1e6;

	// fill hash table
	MyHash<size_t,size_t> hash_table;
	for(size_t i=0; i<entries; i++){
		hash_table.emplace(i,i);
	}

	// find entries
	for(size_t i=0; i<entries; i++){
        REQUIRE(*(hash_table.find(i).second)==i);
	}
}

TEST_CASE( "test colisions", "[MyHash][colisions]")
{
    MyHash<int, std::string> hash_table;

	// set table size = 32
	// set neighborhood 4
	hash_table.emplace(4, "test4");
	hash_table.emplace(5, "test5");
	hash_table.emplace(6, "test6");
	hash_table.emplace(7, "test7");
	hash_table.emplace(8, "test8");
	hash_table.emplace(5, "test5");
	hash_table.emplace(9, "test9");
	hash_table.emplace(8, "test8");
	hash_table.emplace(7, "test7");
	

	REQUIRE(*(hash_table.find(4).second) == "test4");
	REQUIRE(*(hash_table.find(5).second) == "test5");
	REQUIRE(*(hash_table.find(6).second) == "test6");
	REQUIRE(*(hash_table.find(7).second) == "test7");
	REQUIRE(*(hash_table.find(8).second) == "test8");
	REQUIRE(*(hash_table.find(9).second) == "test9");

}

// test simple insert and find
TEST_CASE( "hash cecker", "[MyHash]" ) {
    MyHash<int, std::string> hash_table;

    hash_table.emplace(15, "hello");
    // std::pair<int* , std::string*> toFind;

    // toFind = hash_table.find(15);

    REQUIRE(*(hash_table.find(15).second) == "hello");
}

// // test inserting 5 and exists / doesn't exist
TEST_CASE( "hash multi", "[MyHash]" ) {
    MyHash<int, std::string> hash_table;

    hash_table.emplace(15, "hello");
    hash_table.emplace(10, "hi");
    hash_table.emplace(20, "hi 20");
    hash_table.emplace(25, "hi 25");
    hash_table.emplace(28, "hi 28");

    REQUIRE(hash_table.find(1) == hash_table.end());
    REQUIRE(hash_table.find(10) != hash_table.end());
}

// test insert vector and modify vector externaly
TEST_CASE( "hash with vect", "[MyHash]" ) {
    MyHash<int, std::vector<int>> hash_table;

    hash_table.emplace(1, std::vector<int>{1,2,3});

    // std::pair<int*, std::vector<int>*> toFind;
    // toFind = hash_table.find(1);

    REQUIRE(hash_table.find(1).second->size() == 3);
    hash_table.find(1).second->push_back(7);

    // std::pair<int*, std::vector<int>*> toFind2;
    // toFind2 = hash_table.find(1);
    REQUIRE(hash_table.find(1).second->size() == 4);
    REQUIRE(hash_table.find(1).second->at(0) == 1);
    REQUIRE(hash_table.find(1).second->at(3) == 7);
}

// test if after a rehash (hopefully) a vector pointer remains unchanged
TEST_CASE( "Vector pointer change", "[MyHash]") {
    MyHash<int, std::vector<int>> hash_table;

    hash_table.emplace(1, std::vector<int>{1,2,1});

    std::vector<int>* vpoint = hash_table.find(1).second;

    for (int i = 2; i < 10000; i++) {
        hash_table.emplace(i, std::vector<int>{1,2,i});
    }

    std::vector<int>* vpoint2 = hash_table.find(1).second;

    REQUIRE(vpoint == vpoint2);
}

// test insert SIZE items
TEST_CASE( "hash list", "[MyHash]" ) {
	int size = 1e6;
    // create and fill vector
    std::vector<std::pair<int, std::string>> vect;
    for (int i = 0; i < size; i++) {
        vect.push_back(std::pair<int, std::string> (i, std::to_string(i)));
    }

    // create and fill hash table
    MyHash<int, std::string> hash_table;
    for (int i = 0; i < size; i++) {
        hash_table.emplace(vect.at(i).first, vect.at(i).second);
    }

    // check
    for (int i = 0; i < size; i++) {
        REQUIRE(*(hash_table.find(vect.at(i).first).second) == vect.at(i).second);
    }
}