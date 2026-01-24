#include <iostream>
#include <nmmintrin.h> // compile with -msse4.2 flag, used for crc32

#include <cstdint>
#include <cstddef>
#include <array>
#include <cassert>

#include <sys/mman.h> // used for mmap
#include <memory>    // used for unique_ptr

#include <vector> // used for verifier. TODO: remove after testing
#include <thread>
#include <random> // used for tag calculation

#define LOAD_FACTOR 0.65 // as mention in the paper

struct tuple_t {
    int32_t key;
    uint64_t hash;
    size_t row_id;
};

// paper defined crc32 based hash function
uint64_t hash32(int32_t key, uint32_t seed) {
    uint64_t k = 0x8648DBDB; // paper defined mixing constant
    uint32_t crc = _mm_crc32_u32(seed, key);
    return crc * ((k << 32) + 2);
}

// This is only used as a cast for memory positions
struct lvl3_info_node {
    void * start;
    void * current;
};


// *************************
// *                       *
// *   Tupple Collection   *
// *                       *
// *************************

// for now i am going to assume num_partitions = 16
constexpr size_t num_partitions = 16;

// subject to much change
struct BumpAlloc {
    char *start = nullptr; // a one time modified pointer to store the beggining of the memory chain
    char *current = nullptr;
    char *end = nullptr;

    size_t freeSpace() const {
        return static_cast<size_t>(end - current);
    }

    void addSpace(void *mem, size_t size) {
        if (start != nullptr) {
            char * next_chunk = end;
            current = reinterpret_cast<char*>(mem);
            *(char**)next_chunk = (char*)current; // modify the prev chunk to point to the start of the new chunk
            // printf("storing next ptr on: %p\n", end);
            // printf("for sanity: next_chunk= %p, current= %p\n", next_chunk, current);
            end = start + size - 8;
        }
        else {
            start = reinterpret_cast<char*>(mem);
            current = start;
            end = start + size - 8;
        }
        // printf("bump: %ld %p %p\n", size-8, current, end);
        // current = static_cast<char*>(mem);
        // end = current + size;
    }

    template<typename T>
    T* allocate() {
        assert(freeSpace() >= sizeof(T));
        T* ptr = reinterpret_cast<T*>(current);
        current += sizeof(T);
        // std::cout << "returning ptr" << std::endl;
        // std::cout << "stored " << sizeof(T) << " on: " << ptr << std::endl; 
        return ptr;
    }
};

// level 1
struct GlobalAllocator {
    template <typename ChunkType>
    void* allocate() {
        // std::cout << "size from level1: " << sizeof(ChunkType) << std::endl;
        // return new ChunkType();
        // size_t SIZE = sizeof(ChunkType) + sizeof(char*); // add size for next pointer
        size_t SIZE = sizeof(ChunkType);

        void *mem = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (mem == MAP_FAILED) {
            perror("mmap");
        }

        // mandatory write to map to actuall memory
        int *arr = (int *)mem;
        arr[0] = 0;

        // printf("global: %p , %p \n", (char*)mem, (char*)mem + SIZE);
        return mem;
    }
};

struct LargeChunk {
    static constexpr size_t SIZE = 1 << 20; // 1MB // will have to add 8 here :(
    char data[SIZE];
};

struct SmallChunk {
    static constexpr size_t SIZE = 1 << 12; // 4KB //4088 (170 tuples + 1 pointer) // or 8KB (that can fit 341 tuples + 1 pointer)
    char data[SIZE];
};






struct ChunkA {
    static constexpr size_t SIZE = 232; //104;
    char data[SIZE];
};

struct ChunkB {
    static constexpr size_t SIZE = 56; //32; 
    char data[SIZE];
};




// **********************
// *                    *
// *   Module Testing   *
// *                    *
// **********************

struct consume_module_info {
    void * start;
};


// -> model notes <-
// this class immediatelly allocates the needed space to store all level 3 list data.
// The data is stored using the followin model:
// | start | start | ... | | start | start | ... |
// | curr  | curr  | ... | | curr  | curr  | ... | 
// |-------thread--------| |-------thread--------|
// |----num partitions---|
// |----------------num threads------------------|
// 
// at the start of every consumer module, that module and the aggregator (global) will "comunicate"
// to reserve a slot in the allocated memory for that specific module.
// Then, at the end of the module, it should write all of it's level 3 relevant info.
// Then, the itterator class will be able to itterate a full list for one level 3 entity by doing the following: 
// [->itterator logic<-]
// > start at thread[0] (start of aggregator allocated memory)
// > shift to specific level3 index (example: index 1 -> shift by sizeof lvl3_info_node * 1)
// > go to start
// > itterate until end of chunk (or curr)
// > at end of chunk: load next chunk (using next ptr)
// > loop until curr is found
// > after curr, the thread specific list is over -> move to the next
//   -> shift index again, this time by num_partitions * sizeof lvl3_info_node (if not at final thread)
//   -> this shift will imediatelly give the next thread's level3 of same index.
class aggregator {
private:
    void * start;
    void * results_mem; // this will store all results arrays from consume modules
    void * counts_mem;
    void * lvl2_mem;
    int num_threads = 2;  //6 // arbitrary for testing
public:
    aggregator(int thr_count) : num_threads(thr_count) {
        // std::cout << "aggregator constructing" << std::endl;

        // allocating lvl3 result lists storage
        size_t SIZE = num_partitions * num_threads * sizeof(lvl3_info_node);

        void *mem = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (mem == MAP_FAILED) {
            perror("mmap");
        }

        // mandatory write to map to actuall memory
        int *arr = (int *)mem;
        arr[0] = 0;

        results_mem = mem;

        // allocating counts storage
        void *mem2 = mmap(NULL, num_partitions * num_threads * sizeof(int), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem2 == MAP_FAILED) {
            perror("mmap2");
        }
        arr = (int*)mem2;
        arr[0] = 0;
        counts_mem = mem2;

        // allocating lvl2 chains storage (for dealocation)
        void *mem3 = mmap(NULL, num_threads * sizeof(lvl3_info_node), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem3 == MAP_FAILED) {
            perror("mmap3");
        }
        arr = (int*)mem3;
        arr[0] = 0;
        lvl2_mem = mem3;
    }

    void * reserve_module_memory_position(int id) {
        return (char*)results_mem + (id * num_partitions * sizeof(lvl3_info_node));
    }

    // store specific thread lvl2 list (start and end), by reusing lvl3_info_node
    void collect_module_lvl2_info(int module_id, void *start, void *end) {
        void *lvl2_loc = (char*)lvl2_mem + (module_id * sizeof(lvl3_info_node));
        lvl3_info_node *node = (lvl3_info_node*)lvl2_loc;
        node->start = start;
        node->current = end;
    }

    // store the specific count for the specific thread in counts mem
    void collect_module_counts_info(int module_id, int count_id, int count) {
        void *count_location = (char*)counts_mem + (module_id * num_partitions * sizeof(int)) + (count_id * sizeof(int));
        *(int*)count_location = count;
    }

    void collect_module_info(void * memory_position, int lvl3_num, void * start, void * current) {
        lvl3_info_node * info_nodes = (lvl3_info_node *)memory_position;
        info_nodes[lvl3_num].start = start;
        info_nodes[lvl3_num].current = current;
    }

    int * produce_results() {
        int * counts_arr = (int*)counts_mem;
        int * counts = (int *)malloc(num_partitions*sizeof(int));
        for (int i = 0; i < num_partitions; i++) {
            counts[i] = 0;
        }
        for (int i = 0; i < num_threads; i++) {
            for (int j = 0; j < num_partitions; j++) {
                counts[j] += counts_arr[i*num_partitions + j]; // check!
            }
        }

        return counts;
    }

    // for testing
    void * give_partition_start(int partition_id = 0) {
        // lvl3_info_node * 
        // results_mem + (partition_id * sizeof(lvl3_info_node))
        // return nullptr;
        return ((char*)results_mem) + (partition_id * sizeof(lvl3_info_node));
    }

    void print_counts() {
        int * count = (int*)counts_mem;
        for (int i = 0; i < num_threads; i++) {
            std::cout << "counts for thread " << i << ":" << std::endl;
            for (int j = 0; j < num_partitions; j++) {
                std::cout << "counts[" << j << "] = " << *count << std::endl;
                count++;
            }
        }
    }

    // dummy function just to delay the destructor
    void close() {

    }

    // must ensure this is called after every component that uses the mmap'ed memory
    ~aggregator() {
        munmap(results_mem, num_partitions * num_threads * sizeof(lvl3_info_node));
        munmap(counts_mem, num_partitions * num_threads * sizeof(int));
        
        lvl3_info_node* lvl2_arrays = (lvl3_info_node*)lvl2_mem;
        void *start;
        void *end;
        void *next;
        void *start_next;
        for (int i = 0; i < num_threads; i++) {
            start = lvl2_arrays[i].start;
            end = lvl2_arrays[i].current; 
            if (start == nullptr) {
                continue;
            }
            while ((char*)end - (sizeof(ChunkA) - 8) != start) {
                next = (char*)start + (sizeof(ChunkA) - 8);
                start_next = *(ChunkA**)next;
                munmap(start, sizeof(ChunkA));
                start = start_next;
            }
        }

        munmap(lvl2_mem, num_threads * sizeof(lvl3_info_node));
    }
};

// -> model notes <-
// This class uses the following mental model for every level 3 list:
// chunk                  chunk
// |   tuple  |        -> |   tuple  |
// |   tuple  |      /    |   tuple  |
// |    ...   |     /     |    ...   |
// |   tuple  |    /      |   tuple  |
// |----------|   /       |----------|
// | next ptr | -         | next ptr |-> ... -> nullptr
//
// chunks are fixed size and fit exactly a fixed amount of tuples + one pointer to the next chunk.
// NOTE: this is a mental model. 
// The chuncks are stored in flat slabs of memory allocated using mmap, in a first come first serve model.
// The above structure is stored using the BumpAlloc objects (start, current, end pointers) and the next ptr in each chunk.
// To access them later, we will need for each lvl3 it's start and current pointer.
class consume_module {
private:
    GlobalAllocator &level1;
    BumpAlloc level2;
    std::unique_ptr<BumpAlloc[]> level3;
    std::unique_ptr<size_t[]> counts;
    int num_partitions;
    void * memory_position; // start of memory slot on aggregator.
    aggregator &aggr;

    int module_id; // thread rank
public:
    // should i declare the lvl1 and aggr parameters as refs here? 
    consume_module(GlobalAllocator lvl1, aggregator& aggr, int thr_rank, int num = 16) : level1(lvl1), aggr(aggr), num_partitions(num), level3(std::make_unique<BumpAlloc[]>(num)), counts(std::make_unique<size_t[]>(num)), module_id(thr_rank) {
        // std::cout << "constructing" << std::endl;
        for (int i = 0; i < num_partitions; i++) {
            counts[i] = 0;
        }
        memory_position = aggr.reserve_module_memory_position(module_id);
    }

    void consume(tuple_t tuple) {
        int patrition_bits = 64 - __builtin_ctzll(num_partitions); // change to log as written in paper // this is the shift (note, the shift could actually be different)
        uint64_t pos = tuple.hash >> patrition_bits; // shift by 60 for num_partitions = 16: 4bits

        if (level3[pos].freeSpace() < sizeof(tuple_t)) {
            if (level2.freeSpace() < sizeof(ChunkB)) {
                level2.addSpace(level1.allocate<ChunkA>(), sizeof(ChunkA));
            }
            level3[pos].addSpace(level2.allocate<ChunkB>(), sizeof(ChunkB));
        }
        *level3[pos].template allocate<tuple_t>() = tuple;
        counts[pos]++;
    }

    // debugg function
    void print_info() {
        std::cout << "consumer id for info: " << module_id << std::endl;
        for (int i = 0; i < num_partitions; i++) {
            std::cout << "partition " << i << " has " << counts[i] << " tuples." << std::endl;
        }
    }

    void close() {
        for (int i = 0; i < num_partitions; i++) {
            aggr.collect_module_info(memory_position, i, level3[i].start, level3[i].current);
            aggr.collect_module_counts_info(module_id, i, counts[i]);
        }
        aggr.collect_module_lvl2_info(module_id, level2.start, level2.end); 
    }

    ~consume_module() {
        // std::cout << "destructing" << std::endl;
    }
};

// *************************
// *                       *
// *   Iteration Modules   *
// *                       *
// *************************

// these two modules are used to iterate the consumed tuples after aggregation
// they provide a much simpler api for post proccess

class lvl3_iterator {
private:
    void * info_node_storage_ptr;
    void * reset_save_ptr;
    int info_node_thread_num;
    int num_threads;

    void * start;
    void * curr_chunk_start;
    void * end;
    void * ptr;

    bool done;

    void move_to_next() {
        // std::cout << "entered move to next" << std::endl;

        // if the level3 array has not ended
        ptr = (char*)ptr + sizeof(tuple_t); 
        if (ptr != end) {
            // if there is space in the current chunk
            if (ptr != ((char*)curr_chunk_start + sizeof(ChunkB) - 8)) {
                return;
            }

            // else move to next chunk
            ChunkB *next = reinterpret_cast<ChunkB*>((char*)curr_chunk_start + sizeof(ChunkB) - 8);
            ptr = *(ChunkB**)next;
            curr_chunk_start = ptr;
            return;
        }

        // else move to next level3 array (for level3 of the same index)
        if (info_node_thread_num != num_threads-1) {
            advance_lvl3_thread_array();
            
            // the following should ensure not empty array
            while (start == nullptr && done == false) {
                if (info_node_thread_num != num_threads - 1) {
                    advance_lvl3_thread_array();
                }
                else {
                    done = true;
                }
            }
            return;
        }   

        // end of all tuples (in specific partition)
        done = true;
    }

    // move to start of next lvl3 array for specific partition
    void advance_lvl3_thread_array() {
        info_node_storage_ptr = (char*)info_node_storage_ptr + (num_partitions * sizeof(lvl3_info_node));
        lvl3_info_node *info = reinterpret_cast<lvl3_info_node*>(info_node_storage_ptr);
        start = info->start;
        curr_chunk_start = start;
        end = info->current;
        ptr = start;
        info_node_thread_num++;
    }

    void init_iter(void * first_ptr) { // also used for reset
        info_node_storage_ptr = first_ptr;
        info_node_thread_num = 0;
        lvl3_info_node *info = reinterpret_cast<lvl3_info_node*>(first_ptr);
        start = info->start;
        curr_chunk_start = start;
        end = info->current;
        ptr = start;
        done = false;

        while (start == nullptr && done == false) {
            if (info_node_thread_num != num_threads - 1) {
                advance_lvl3_thread_array();
            }
            else {
                done = true;
            }
        }
    }

public:
    lvl3_iterator(void * first_ptr, int thread_count=2) : info_node_storage_ptr(first_ptr), reset_save_ptr(first_ptr), num_threads(thread_count) {
        init_iter(first_ptr);
    }

    void * get_ptr() {
        return this->ptr;
    }

    // cheater function: does not actually compare, but is used to end the range loop for an iterator using the done flag
    bool operator!=(lvl3_iterator& dummy) {
        return !done;
    }

    lvl3_iterator& operator++() {
        move_to_next();
        return *this;
    }

    tuple_t operator*(){
        tuple_t *tup = reinterpret_cast<tuple_t*>(ptr);
        return *tup;
    }

    void reset() {
        init_iter(reset_save_ptr);
    }
};

// wraper class to allow range itteration.
// this class can be used with an iterator after it's creation or after a reset.
class Range{
private:
    lvl3_iterator source;
public:
    Range(const lvl3_iterator source) : source(source) {
    }

    lvl3_iterator begin() {
        return source;
    }

    lvl3_iterator end() {
        return source;
    }
};



// ********************
// *                  *
// *   Post Process   *
// *                  *
// ********************

// note: from what i understand, shift should be 64 - log(num_partitions), so that it can shift the values to the top bits.
// in this test file, num_partitons = 16, so 4 bits. meaning the shift should be 60, to shift all values to the top 4 bits.

uint64_t SHIFT = 60; // for now, i will keep 16 directory buckets, so shift is 60.
class data_placeholder {
private:

    uint64_t shift;
    std::unique_ptr<uint64_t[]> directory;
    size_t tuple_storage_size;
    void * tuple_storage;

    // lvl3_iterator array
    lvl3_iterator * partition_tuples; // todo: change to unique_ptr?

    // Credit to efthimi
    uint16_t tags[1 << 11]; // Precalculated 4 bit Bloom filter tags
    void precalc_tags() { 
        uint16_t idx = 0;
        for (int a = 0; a < 13; ++a)
            for (int b = a + 1; b < 14; ++b)
                for (int c = b + 1; c < 15; ++c)
                    for (int d = c + 1; d < 16; ++d)
                        tags[idx++] = static_cast<uint16_t>((1u << a) | (1u << b) | (1u << c) | (1u << d));
        std::mt19937 rng(1337);
        std::uniform_int_distribution<int> dist(0, idx - 1);
        while (idx < (1 << 11)) tags[idx++] = tags[dist(rng)];
    }


    bool could_contain(uint16_t entry, uint64_t hash) {
        uint16_t slot = ((uint32_t)hash) >> (32-11);
        uint16_t tag = tags[slot];
        return !(tag & ~entry);
    }

    // dummy produce to test
    // TODO: implement
    void produce(tuple_t *tup) {
        std::cout << "produced tuple: key = " << tup->key << ", row = " << tup->row_id << std::endl;
    }

    void produce_matches(int32_t key, uint64_t slot, uint64_t entry) {
        tuple_t *start;
        if (slot == 0) {
            start = (tuple_t*)tuple_storage;
        }
        else {
            start = (tuple_t *)(directory[slot-1] >> 16); // maybe an if for slot = 0?
        }
        tuple_t *end = (tuple_t*)(entry >> 16);
        
        for (tuple_t *cur = start; cur != end; ++cur) {
            if (cur->key == key) {
                produce(cur);
            }
        }
    }

public:
    data_placeholder(size_t size, lvl3_iterator *tups, uint64_t sh = SHIFT) : tuple_storage_size(size), partition_tuples(tups), shift(sh), directory(std::make_unique<uint64_t[]>(1 << (64 - shift))) {
        
        // mmap tuple storage
        void *mem = mmap(NULL, tuple_storage_size * sizeof(tuple_t), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem == MAP_FAILED) {
            perror("mmap2");
        }
        int *arr = (int*)mem;
        arr[0] = 0;
        tuple_storage = mem;

        precalc_tags();
    }

    uint16_t compute_tag(uint64_t hash) {
        uint16_t slot = ((uint32_t)hash >> (32 - 11));
        return tags[slot];
    }

    void post_process_build(uint64_t partition, uint64_t prev_count) {
        for (tuple_t tuple : Range(partition_tuples[partition])) {
            uint64_t slot = tuple.hash >> shift;
            directory[slot] += sizeof(tuple_t) << 16;
            directory[slot] |= compute_tag(tuple.hash);
        }

        uint64_t cur = (uint64_t)((tuple_t *)tuple_storage + prev_count);
        uint64_t k = 64 - shift;
        uint64_t start = (partition << k) / num_partitions;
        uint64_t end = ((partition + 1) << k) / num_partitions;
        for (uint64_t i = start; i < end; ++i) {
            uint64_t val = directory[i] >> 16;
            directory[i] = (cur << 16) | ((uint16_t)directory[i]);
            cur += val;
        }

        // reset tuple iterator
        // note: lvl3 iterators were writen for one time iteration, so we have to reset them here
        partition_tuples[partition].reset();
        for (tuple_t tuple : Range(partition_tuples[partition])) {
            uint64_t slot = tuple.hash >> shift;
            tuple_t *target = (tuple_t*)(directory[slot] >> 16);
            *target = tuple;
            directory[slot] += sizeof(tuple_t) << 16;
        }
    }

    // debbuging function
    void * expose_tuple_storage() {
        return tuple_storage;
    }


    void lookup(int32_t key, uint64_t hash) {
        uint64_t slot = hash >> shift;
        uint64_t entry = directory[slot];
        if (!could_contain((uint16_t)entry, hash)) {
            return;
        }
        produce_matches(key, slot, entry);
    }
};





//  =======================
// |***********************|
// |*                     *|
// |*   Unchained Class   *|
// |*                     *|
// |***********************|
//  =======================

class Unchained_Hashtable {
private:
    int num_threads;
    int num_consume_partitions;
    int num_dir_partitions;

    uint64_t shift;
    std::unique_ptr<uint64_t[]> directory;
    // std::unique_ptr<lvl3_iterator[]> partition_tuples;
    lvl3_iterator * partition_tuples;
    size_t tuple_storage_size;
    void * tuple_storage;

    // Credit to efthimi
    uint16_t tags[1 << 11]; // Precalculated 4 bit Bloom filter tags
    void precalc_tags() { 
        uint16_t idx = 0;
        for (int a = 0; a < 13; ++a)
            for (int b = a + 1; b < 14; ++b)
                for (int c = b + 1; c < 15; ++c)
                    for (int d = c + 1; d < 16; ++d)
                        tags[idx++] = static_cast<uint16_t>((1u << a) | (1u << b) | (1u << c) | (1u << d));
        std::mt19937 rng(1337);
        std::uniform_int_distribution<int> dist(0, idx - 1);
        while (idx < (1 << 11)) tags[idx++] = tags[dist(rng)];
    }

    void post_process_build(uint64_t partition, uint64_t prev_count) {
        
        for (tuple_t tuple : Range(partition_tuples[partition])) {
            uint64_t slot = tuple.hash >> shift;
            directory[slot] += sizeof(tuple_t) << 16;
            directory[slot] |= compute_tag(tuple.hash);
        }

        uint64_t cur = (uint64_t)((tuple_t *)tuple_storage + prev_count);
        uint64_t k = 64 - shift;
        uint64_t start = (partition << k) / num_partitions;
        uint64_t end = ((partition + 1) << k) / num_partitions;
        for (uint64_t i = start; i < end; ++i) {
            uint64_t val = directory[i] >> 16;
            directory[i] = (cur << 16) | ((uint16_t)directory[i]);
            cur += val;
        }

        // reset tuple iterator
        // note: lvl3 iterators were writen for one time iteration, so we have to reset them here
        partition_tuples[partition].reset();
        for (tuple_t tuple : Range(partition_tuples[partition])) {
            uint64_t slot = tuple.hash >> shift;
            tuple_t *target = (tuple_t*)(directory[slot] >> 16);
            *target = tuple;
            directory[slot] += sizeof(tuple_t) << 16;
        }
    }

    bool could_contain(uint16_t entry, uint64_t hash) {
        uint16_t slot = ((uint32_t)hash) >> (32-11);
        uint16_t tag = tags[slot];
        return !(tag & ~entry);
    }

    // dummy produce to test
    // TODO: implement
    void produce(tuple_t *tup) {
        std::cout << "produced tuple: key = " << tup->key << ", row = " << tup->row_id << std::endl;
    }

    void produce_matches(int32_t key, uint64_t slot, uint64_t entry) {
        tuple_t *start;
        if (slot == 0) {
            start = (tuple_t*)tuple_storage;
        }
        else {
            start = (tuple_t *)(directory[slot-1] >> 16); // maybe an if for slot = 0?
        }
        tuple_t *end = (tuple_t*)(entry >> 16);
        
        for (tuple_t *cur = start; cur != end; ++cur) {
            if (cur->key == key) {
                produce(cur);
            }
        }
    }

public:
    GlobalAllocator level1;
    aggregator aggr;

    // both num_consume_partitions and num_directory_partitions MUST be powers of 2
    Unchained_Hashtable(int num_thr, int partitions_consume, int partitions_dir) : num_threads(num_thr), num_consume_partitions(partitions_consume), num_dir_partitions(partitions_dir), aggr(num_thr) {
        // shift = 60;
        shift = 64 - __builtin_ctzll(num_dir_partitions);
    }

    void end_collection() {
        int * counts = aggr.produce_results();

        lvl3_iterator * iters = (lvl3_iterator*)malloc(16*sizeof(lvl3_iterator));
        for (int i = 0; i < num_partitions; i++) {
            iters[i] = lvl3_iterator(aggr.give_partition_start(i), num_threads);
        }

        tuple_storage_size = 0;
        for (int i = 0; i < num_partitions; i++) {
            tuple_storage_size += counts[i];
        }

        
        // directory(std::make_unique<uint64_t[]>(1 << (64 - shift)))
        directory = std::make_unique<uint64_t[]>(1 << (64 - shift));
        
        partition_tuples = (lvl3_iterator*)malloc(16*sizeof(lvl3_iterator));
        // partition_tuples = std::make_unique<lvl3_iterator[]>(num_partitions);
        for (int i = 0; i < num_partitions; i++) {
            partition_tuples[i] = lvl3_iterator(aggr.give_partition_start(i), num_threads);
        }
        
        // mmap tuple storage
        void *mem = mmap(NULL, tuple_storage_size * sizeof(tuple_t), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem == MAP_FAILED) {
            perror("mmap2");
        }
        int *arr = (int*)mem;
        arr[0] = 0;
        tuple_storage = mem;
        
        precalc_tags();
        
        // threadable
        int total_counts = 0;
        for (int i = 0; i < num_partitions; i++) {
            post_process_build(i, total_counts);
            total_counts += counts[i];
        }
    }

    void lookup(int32_t key, uint64_t hash) {
        uint64_t slot = hash >> shift;
        uint64_t entry = directory[slot];
        if (!could_contain((uint16_t)entry, hash)) {
            return;
        }
        produce_matches(key, slot, entry);
    }

    uint16_t compute_tag(uint64_t hash) {
        uint16_t slot = ((uint32_t)hash >> (32 - 11));
        return tags[slot];
    }

    int get_num_partitions() {
        return num_partitions;
    }
};


















// *******************
// *                 *
// *   Testing Env   *
// *                 *
// *******************

class verifier {
private:
    std::unique_ptr<std::vector<tuple_t>[]> vects;
    std::unique_ptr<size_t[]> counts;
    int num_partitions;
public:
    verifier(int num_part) : num_partitions(num_part) , vects(std::make_unique<std::vector<tuple_t>[]>(num_part)), counts(std::make_unique<size_t[]>(num_part)) {
        for (int i = 0; i < num_partitions; i++) {
            counts[i] = 0;
        }
    }

    // fill
    void consume(tuple_t tup) {
        // find partition
        // static constexpr
        int patrition_bits = 64 - __builtin_ctzll(num_partitions); // change to log as written in paper
        uint64_t part = tup.hash >> patrition_bits;
        std::cout << "part position: " << part << std::endl;
        int pos = part;
        vects[pos].emplace_back(tup);
    }

    // check by removing matches
    void check(tuple_t tup) {
        // find partition
        int pos = 0;
        for (auto iter = vects[pos].begin(); iter != vects[pos].end(); ++iter) {
            if (iter->key == tup.key && iter->row_id == tup.row_id) {
                vects[pos].erase(iter);
                break;
            }
        }
    }

    int state() {
        int sum = 0;
        for (int i = 0; i < num_partitions; i++) {
            std::cout << "size of " << i << ": " << vects[i].size() << std::endl;
            sum += vects[i].size(); 
        }
        return sum;
    }

    // check if all vectors are empty
    int verify() {
        for (int i = 0; i < num_partitions; i++) {
            if (vects[i].size() != 0) {
                return 1;
            }
        }

        return 0;
    }


};


tuple_t gen_tup_2(int32_t key, size_t row_id) {
    tuple_t tup;
    tup.key = key;
    tup.row_id = row_id;
    tup.hash = hash32(key, 0);
    // std::cout << "key: " << key << ", hash: " << tup.hash << std::endl;
    return tup;
}

// ==== Seventh Test ====
void func(int rank, tuple_t* tup_list, int tup_list_size, GlobalAllocator& level1, aggregator& aggr) {
    consume_module module(level1, aggr, rank);
 
    for (int i = 0; i < tup_list_size; i++) {
        module.consume(tup_list[i]);
    }

    // module.print_info();

    module.close();
}

void worker(int rank, tuple_t* tup_list, int tup_list_size, Unchained_Hashtable &ht) {
    consume_module module(ht.level1, ht.aggr, rank, ht.get_num_partitions());

    for (int i = 0; i < tup_list_size; i++) {
        module.consume(tup_list[i]);
    }

    module.close();
}

// int main() {
//     int num_thr = 3;

//     tuple_t* l1 = (tuple_t*)malloc(2*sizeof(tuple_t));
//     l1[0] = gen_tup_2(0, 1);
//     l1[1] = gen_tup_2(0, 2);

//     tuple_t* l2 = (tuple_t*)malloc(2*sizeof(tuple_t));
//     l2[0] = gen_tup_2(0, 3);
//     l2[1] = gen_tup_2(0, 4);

//     tuple_t* l3 = (tuple_t*)malloc(4*sizeof(tuple_t));
//     l3[0] = gen_tup_2(1, 5);
//     l3[1] = gen_tup_2(2, 6);
//     l3[2] = gen_tup_2(3, 7);
//     l3[3] = gen_tup_2(4, 8);

//     GlobalAllocator level1;
//     aggregator aggr(num_thr);

//     std::thread t1(func, 0, l1, 2, std::ref(level1), std::ref(aggr)); // std::ref is necessary when passing references, but should not be needed on final ver
//     std::thread t2(func, 1, l2, 2, std::ref(level1), std::ref(aggr));
//     std::thread t3(func, 2, l3, 4, std::ref(level1), std::ref(aggr));

//     t1.join();
//     t2.join();
//     t3.join();

//     void * iter_ptr = aggr.give_partition_start(0); // passed check
//     lvl3_iterator iter(iter_ptr);
//     std::cout << "partition 0:" << std::endl;
//     for (auto it : Range(iter)) {
//         tuple_t test_tup = it;
//         std::cout << "key = " << test_tup.key << " row = " << test_tup.row_id << std::endl;
//     }

//     iter.reset();
//     std::cout << "again after reset:" << std::endl;
//     for (auto it : Range(iter)) {
//         tuple_t test_tup = it;
//         std::cout << "key = " << test_tup.key << " row = " << test_tup.row_id << std::endl;
//     }


//     // aggr.print_counts(); // passed check

//     // void *iter_ptr;
//     // for (int i = 0; i < num_partitions; i++) {
//     //     iter_ptr = aggr.give_partition_start(i);
//     //     lvl3_iterator iter(iter_ptr, num_thr);
//     //     std::cout << "partition " << i << ":" << std::endl;
//     //     for (tuple_t tup : Range(iter)) {
//     //         std::cout << "key = " << tup.key << " row = " << tup.row_id << std::endl;
//     //     }
//     // }

//     // memory deallocation
//     free(l1);
//     free(l2);
//     free(l3);
//     // aggr.close();
// }

// int main() {
//     int num_thr = 6; // my cpu thread count
//     int per_thread = 10;

//     int num = 1;
//     tuple_t ** l = (tuple_t**)malloc(num_thr*sizeof(tuple_t*));

//     for (int i = 0; i < num_thr; i++) {
//         l[i] = (tuple_t*)malloc(per_thread*sizeof(tuple_t));
//         for (int j = 0; j < per_thread; j++) {
//             if (num == 58) {
//                 l[i][j] = gen_tup_2(10, num);
//             }
//             else {
//                 l[i][j] = gen_tup_2(num, num);
//             }
//             num++;
//         }
//     }

//     GlobalAllocator level1;
//     aggregator aggr(num_thr);

//     std::thread *t = (std::thread*)malloc(num_thr*sizeof(std::thread));
//     for (int i = 0; i < num_thr; i++) {
//         t[i] = std::thread(func, i, l[i], per_thread, std::ref(level1), std::ref(aggr));
//     }

//     for (int i = 0; i < num_thr; i++) {
//         t[i].join();
//     }

//     // void *iter_ptr;
//     // for (int i = 0; i < num_partitions; i++) {
//     //     iter_ptr = aggr.give_partition_start(i);
//     //     lvl3_iterator iter(iter_ptr, num_thr);
//     //     std::cout << "partition " << i << ":" << std::endl;
//     //     for (tuple_t tup : Range(iter)) {
//     //         std::cout << "key = " << tup.key << " row = " << tup.row_id << std::endl;
//     //     }
//     // }

//     // // print counts from aggregator
//     int * counts = aggr.produce_results();
//     // for (int i = 0; i < num_partitions; i++) {
//     //     std::cout << "partintion " << i << " has " << counts[i] << " tuples" << std::endl;
//     // }

//     // testing post process funcs
//     lvl3_iterator * iters = (lvl3_iterator*)malloc(16*sizeof(lvl3_iterator));
//     for (int i = 0; i < num_partitions; i++) {
//         iters[i] = lvl3_iterator(aggr.give_partition_start(i), num_thr);
//     }
//     data_placeholder data(60, iters);
//     // data.post_process_build(0, 0);

//     int total_counts = 0;
//     for (int i = 0; i < num_partitions; i++) {
//         data.post_process_build(i, total_counts);
//         total_counts += counts[i];
//     }
//     // by this point, the directory and tuple storage should be complete

//     // // print all tuples from tuple storage
//     // tuple_t * tup_stor = (tuple_t*)data.expose_tuple_storage();
//     // std::cout << "tuple storage: " << std::endl;
//     // for (int i = 0; i < 60; i++) {
//     //     std::cout << "pos " << i << ": key = " << tup_stor[i].key << ", row = " << tup_stor[i].row_id << std::endl;
//     // }

//     data.lookup(10, hash32(10, 0));
// }

int main() {
    int num_thr = 6; // my cpu thread count
    int per_thread = 10;

    int num = 1;
    tuple_t ** l = (tuple_t**)malloc(num_thr*sizeof(tuple_t*));

    for (int i = 0; i < num_thr; i++) {
        l[i] = (tuple_t*)malloc(per_thread*sizeof(tuple_t));
        for (int j = 0; j < per_thread; j++) {
            if (num == 58) {
                l[i][j] = gen_tup_2(10, num);
            }
            else {
                l[i][j] = gen_tup_2(num, num);
            }
            num++;
        }
    }

    Unchained_Hashtable ht(num_thr, 16, 16);
    
    
    std::thread *t = (std::thread*)malloc(num_thr*sizeof(std::thread));
    for (int i = 0; i < num_thr; i++) {
        t[i] = std::thread(worker, i, l[i], per_thread, std::ref(ht));
    }
    
    for (int i = 0; i < num_thr; i++) {
        t[i].join();
    }
    
    ht.end_collection();

    // data.lookup(10, hash32(10, 0));
    ht.lookup(10, hash32(10, 0));
}