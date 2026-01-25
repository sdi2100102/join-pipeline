#include <catch2/catch_test_macros.hpp>
#include "unchained.h"
#include <random>
#include <thread>
#include <iostream>

#define DEBUG 0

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
    int per_thread = 1000;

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