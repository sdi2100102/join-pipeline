#include <catch2/catch_test_macros.hpp>
#include "unchained.h"
#include <random>
#include <iostream>

#define DEBUG 0

// constexpr uint64_t partition_bits = 2;
// constexpr uint64_t shift = 64-partition_bits;
// static uint64_t directory_storage[(1 << (64 - shift)) + 1] = {0};
// static uint64_t* directory = directory_storage + 1;

// uint16_t tags[1 << 11]; // Precalculated 4 bit Bloom filter tags

// void init_tags()
// {
// 	static bool initialized = false;
// 	if (initialized) return;
// 	uint16_t idx = 0;
// 	for (int a = 0; a < 13; ++a)
// 		for (int b = a + 1; b < 14; ++b)
// 			for (int c = b + 1; c < 15; ++c)
// 				for (int d = c + 1; d < 16; ++d)
// 					tags[idx++] = static_cast<uint16_t>((1u << a) | (1u << b) | (1u << c) | (1u << d));
// 	std::mt19937 rng(1337);
// 	std::uniform_int_distribution<int> dist(0, idx - 1);
// 	while (idx < (1 << 11)) tags[idx++] = tags[dist(rng)];
// 	initialized = true;
// }

// bool could_contain(uint16_t entry, uint64_t hash) {
// 	uint16_t slot = ((uint32_t)hash) >> (32 - 11); // shr
// 	uint16_t tag = tags[slot]; // mov
// 	return !(tag & ~entry); // andn
// }

// uint16_t compute_tag(uint64_t hash) {
// 	uint16_t slot = ((uint32_t)hash) >> (32 - 11);
// 	return tags[slot];
// }

// void produce(tuple_t* cur)
// {
// 	if(DEBUG) printf("key: %d, hash: %lu, row_id: %zu\n", cur->key, cur->hash, cur->row_id);
// }

// void produce_matches(int32_t key, uint64_t slot, uint64_t entry)
// {
// 	tuple_t* start = reinterpret_cast<tuple_t*>(directory[slot-1] >> 16);
// 	tuple_t* end = reinterpret_cast<tuple_t*>(entry >> 16);
// 	for(tuple_t* cur = start; cur != end; ++cur )
// 		if(cur->key == key)
// 			produce(cur);
// }

// void lookup(int32_t key, uint64_t hash)
// {
// 	uint64_t slot = hash >> shift;
// 	uint64_t entry = directory[slot];
// 	if (!could_contain((uint16_t)entry, hash)) return;
// 	produce_matches(key,slot,entry);
// }

// bool contains_key(int32_t key, uint64_t hash)
// {
// 	uint64_t slot = hash >> shift;
// 	uint64_t entry = directory[slot];
// 	if (!could_contain((uint16_t)entry, hash)) return false;
// 	tuple_t* start = reinterpret_cast<tuple_t*>(directory[slot-1] >> 16);
// 	tuple_t* end = reinterpret_cast<tuple_t*>(entry >> 16);
// 	for (tuple_t* cur = start; cur != end; ++cur)
// 		if (cur->key == key)
// 			return true;
// 	return false;
// }

// TEST_CASE("Deterministic keys")
// {
// 	init_tags();
// 	uint32_t seed = 0;

// 	tuple_t tuple_storage[16];
// 	tuple_t tmp[16];
// 	uint64_t counts[4] = {0,0,0,0};
// 	for (int i = 0; i < 16; i++) {
// 		tmp[i].key = i;
// 		tmp[i].hash = hash32(seed,tmp[i].key);
// 		tmp[i].row_id = i;
// 		counts[tmp[i].hash >> shift]++;
// 	}
// 	uint64_t offsets[4];
// 	offsets[0] = 0;
// 	for (int p = 1; p < 4; ++p) offsets[p] = offsets[p-1] + counts[p-1];
// 	uint64_t pos[4] = {offsets[0], offsets[1], offsets[2], offsets[3]};
// 	for (int i = 0; i < 16; i++) {
// 		uint64_t part = tmp[i].hash >> shift;
// 		tuple_storage[pos[part]++] = tmp[i];
// 	}

// 	directory[-1]=reinterpret_cast<uint64_t>(&tuple_storage[offsets[0]])<<16;
// 	directory[0]=reinterpret_cast<uint64_t>(&tuple_storage[offsets[1]])<<16;
// 	directory[1]=reinterpret_cast<uint64_t>(&tuple_storage[offsets[2]])<<16;
// 	directory[2]=reinterpret_cast<uint64_t>(&tuple_storage[offsets[3]])<<16;
// 	directory[3]=reinterpret_cast<uint64_t>(&tuple_storage[16])<<16;

// 	// Compute tags for each tuple in each partition
// 	for (int i = 0; i < 16; i++) {
// 		uint64_t slot = tmp[i].hash >> shift;
// 		directory[slot] |= compute_tag(tmp[i].hash);
// 	}

// 	if(DEBUG) printf("Tuple storage:\n");
// 	for (int i = 0; i < 16; i++) {
// 		if(DEBUG) printf("  [%d] key: %d, hash: %lu, row_id: %zu, addr: %lu\n", i, tuple_storage[i].key, tuple_storage[i].hash, tuple_storage[i].row_id, reinterpret_cast<uint64_t>(&tuple_storage[i]));
// 	}

// 	if(DEBUG) printf("Directory:\n");
// 	for (int i = 0; i < 4; i++) {
// 		if(DEBUG) printf("  [%d] %lu\n", i, directory[i]>>16);
// 	}

// 	int32_t key = 7;
// 	lookup(key,hash32(seed,key));

// 	// verify every original key is reachable
// 	for (int k = 0; k < 16; ++k) {
// 		REQUIRE(contains_key(k, hash32(seed, k)));
// 	}
// }

// TEST_CASE("Random keys")
// {
// 	init_tags();
// 	uint32_t seed = 42;
// 	constexpr int num_tuples = 1000;

// 	tuple_t tuple_storage[num_tuples];
// 	tuple_t tmp[num_tuples];
// 	uint64_t counts[4] = {0,0,0,0};
	
// 	srand(seed);
// 	for (int i = 0; i < num_tuples; i++) {
// 		tmp[i].key = rand() % 500;
// 		tmp[i].hash = hash32(seed, tmp[i].key);
// 		tmp[i].row_id = i;
// 		counts[tmp[i].hash >> shift]++;
// 	}
	
// 	uint64_t offsets[4];
// 	offsets[0] = 0;
// 	for (int p = 1; p < 4; ++p) offsets[p] = offsets[p-1] + counts[p-1];
// 	uint64_t pos[4] = {offsets[0], offsets[1], offsets[2], offsets[3]};
// 	for (int i = 0; i < num_tuples; i++) {
// 		uint64_t part = tmp[i].hash >> shift;
// 		tuple_storage[pos[part]++] = tmp[i];
// 	}

// 	directory[-1] = reinterpret_cast<uint64_t>(&tuple_storage[offsets[0]]) << 16;
// 	directory[0] = reinterpret_cast<uint64_t>(&tuple_storage[offsets[1]]) << 16;
// 	directory[1] = reinterpret_cast<uint64_t>(&tuple_storage[offsets[2]]) << 16;
// 	directory[2] = reinterpret_cast<uint64_t>(&tuple_storage[offsets[3]]) << 16;
// 	directory[3] = reinterpret_cast<uint64_t>(&tuple_storage[num_tuples]) << 16;

// 	for (int i = 0; i < num_tuples; i++) {
// 		uint64_t slot = tmp[i].hash >> shift;
// 		directory[slot] |= compute_tag(tmp[i].hash);
// 	}

// 	for (int i = 0; i < num_tuples; ++i) {
// 		REQUIRE(contains_key(tmp[i].key, tmp[i].hash));
// 	}
// }




void thread_worker(int rank, tuple_t* tup_list, int tup_list_size, Unchained_Hashtable& ht) {
	consume_module module(ht, rank);
	
	
	for (int i = 0; i < tup_list_size; i++) {
		module.consume(tup_list[i]);
    }
	
    module.close();
}

tuple_t gen_tup(int32_t key, size_t row_id) {
	tuple_t tup;
    tup.key = key;
    tup.row_id = row_id;
    tup.hash = hash32(key, 0);
    // std::cout << "key: " << key << ", hash: " << tup.hash << std::endl;
    return tup;
}

// cheater test, does not include any assertions yet
TEST_CASE("First class test") {
	// REQUIRE(1 == 1);
	int num_thr = 1; // my cpu thread count
    int per_thread = 2;

    int num = 1;
    tuple_t ** l2 = (tuple_t**)malloc(num_thr*sizeof(tuple_t*));

    for (int i = 0; i < num_thr; i++) {
        l2[i] = (tuple_t*)malloc(per_thread*sizeof(tuple_t));
        for (int j = 0; j < per_thread; j++) {
            if (num == 58) {
                l2[i][j] = gen_tup(10, num);
            }
            else {
                l2[i][j] = gen_tup(num, num);
            }
            num++;
        }
    }

	
    Unchained_Hashtable ht(num_thr, 16, 16);
	
	// std::thread *t = (std::thread*)malloc(num_thr*sizeof(std::thread));
	std::vector<std::thread> t(num_thr);
    for (int i = 0; i < num_thr; i++) {
		t[i] = std::thread(thread_worker, i, l2[i], per_thread, std::ref(ht));
    }
    
    for (int i = 0; i < num_thr; i++) {
		t[i].join();
    }
    
    ht.end_collection();

	ht.lookup(10, hash32(10, 0));

	// free(t);
	for (int i = 0; i < num_thr; i++) {
		free(l2[i]);
	}
	free(l2);
}

class checker {
private:
	static int count;
public:

	static void visitor(size_t row_id) {
		count++;
	}

	static int get_counter() {
		return count;
	}

	static void reset() {
		count = 0;
	}
};

int checker::count = 0;

void thread_worker_2(int rank, tuple_t* tup_list, int tup_list_size, Unchained_Hashtable& ht) {
	consume_module module(ht, rank);
	
	
	for (int i = 0; i < tup_list_size; i++) {
		module.consume(tup_list[i]);
    }
	
    module.close();
}


TEST_CASE("class test with counter") {
	int num_thr = 6; // my cpu thread count
    int per_thread = 10;

    int num = 1;
    tuple_t ** l = (tuple_t**)malloc(num_thr*sizeof(tuple_t*));

    for (int i = 0; i < num_thr; i++) {
        l[i] = (tuple_t*)malloc(per_thread*sizeof(tuple_t));
        for (int j = 0; j < per_thread; j++) {
            if (num == 58) {
                l[i][j] = gen_tup(10, num);
            }
            else {
                l[i][j] = gen_tup(num, num);
            }
            num++;
        }
    }

	
    Unchained_Hashtable ht(num_thr, 16, 16);
	std::vector<std::thread> t(num_thr);
    for (int i = 0; i < num_thr; i++) {
		t[i] = std::thread(thread_worker_2, i, l[i], per_thread, std::ref(ht));
    }
    
    for (int i = 0; i < num_thr; i++) {
		t[i].join();
    }
    
    ht.end_collection();

	// ht.lookup(10, hash32(10, 0));
	ht.lookup(10, checker::visitor);
	// std::cout << "count: " << checker::get_counter() << std::endl;
	REQUIRE(checker::get_counter() == 2);
}


TEST_CASE("class test non existant keys") {
	int num_thr = 6; // my cpu thread count
    int per_thread = 10;

    int num = 1;
    tuple_t ** l = (tuple_t**)malloc(num_thr*sizeof(tuple_t*));

    for (int i = 0; i < num_thr; i++) {
        l[i] = (tuple_t*)malloc(per_thread*sizeof(tuple_t));
        for (int j = 0; j < per_thread; j++) {
            if (num == 58) {
                l[i][j] = gen_tup(10, num);
            }
            else {
                l[i][j] = gen_tup(num, num);
            }
            num++;
        }
    }

	
    Unchained_Hashtable ht(num_thr, 16, 16);
	std::vector<std::thread> t(num_thr);
    for (int i = 0; i < num_thr; i++) {
		t[i] = std::thread(thread_worker_2, i, l[i], per_thread, std::ref(ht));
    }
    
    for (int i = 0; i < num_thr; i++) {
		t[i].join();
    }
    
    ht.end_collection();

	checker::reset();

	// ht.lookup(10, hash32(10, 0));
	ht.lookup(61, checker::visitor);
	ht.lookup(65, checker::visitor);
	ht.lookup(100, checker::visitor);

	// std::cout << "count: " << checker::get_counter() << std::endl;
	REQUIRE(checker::get_counter() == 0);
}



TEST_CASE("class test different consume and directory partitions") {
	int num_thr = 6; // my cpu thread count
    int per_thread = 10;

    int num = 1;
    tuple_t ** l = (tuple_t**)malloc(num_thr*sizeof(tuple_t*));

    for (int i = 0; i < num_thr; i++) {
        l[i] = (tuple_t*)malloc(per_thread*sizeof(tuple_t));
        for (int j = 0; j < per_thread; j++) {
            if (num == 58) {
                l[i][j] = gen_tup(10, num);
            }
            else {
                l[i][j] = gen_tup(num, num);
            }
            num++;
        }
    }

	
    Unchained_Hashtable ht(num_thr, 16, 32);
	std::vector<std::thread> t(num_thr);
    for (int i = 0; i < num_thr; i++) {
		t[i] = std::thread(thread_worker, i, l[i], per_thread, std::ref(ht));
    }
    
    for (int i = 0; i < num_thr; i++) {
		t[i].join();
    }
    
    ht.end_collection();

	checker::reset();

	// ht.lookup(10, hash32(10, 0));
	ht.lookup(10, checker::visitor);
	ht.lookup(5, checker::visitor);

	// std::cout << "count: " << checker::get_counter() << std::endl;
	REQUIRE(checker::get_counter() == 3);
}



TEST_CASE("class test larger insertion size") {
	int num_thr = 6; // my cpu thread count
    int per_thread = 100;

    int num = 1;
    tuple_t ** l = (tuple_t**)malloc(num_thr*sizeof(tuple_t*));

    for (int i = 0; i < num_thr; i++) {
        l[i] = (tuple_t*)malloc(per_thread*sizeof(tuple_t));
        for (int j = 0; j < per_thread; j++) {
            if (num == 58) {
                l[i][j] = gen_tup(10, num);
            }
            else {
                l[i][j] = gen_tup(num, num);
            }
            num++;
        }
    }

	
	
    Unchained_Hashtable ht(num_thr, 16, 16);
	std::vector<std::thread> t(num_thr);
    for (int i = 0; i < num_thr; i++) {
		t[i] = std::thread(thread_worker, i, l[i], per_thread, std::ref(ht));
    }
    
    for (int i = 0; i < num_thr; i++) {
		t[i].join();
    }

    
	// std::cout << "here" << std::endl;
    ht.end_collection();

	checker::reset();

	// ht.lookup(10, hash32(10, 0));
	ht.lookup(10, checker::visitor); // 2 results
	ht.lookup(5, checker::visitor);
	ht.lookup(589, checker::visitor);

	// std::cout << "count: " << checker::get_counter() << std::endl;
	REQUIRE(checker::get_counter() == 4);
}