// #include <iostream>

#include "unchained.h"

#include <iostream>

#include <cstdint>
#include <cstddef>
#include <array>
#include <cassert>

#include <sys/mman.h> // used for mmap
#include <memory>    // used for unique_ptr
#include <random> // used for tag calculation
#include <thread> // used for std::thread


// TODO: remove!
// for now i am going to assume num_partitions = 16
constexpr size_t num_partitions = 16;


// This is only used as a cast for memory positions
struct lvl3_info_node {
    void * start;
    void * current;
};

// ***********************
// *                     *
// *   Bumb allocators   *
// *                     *
// ***********************

// // Thread local allocators (lvl2 and lvl3)
// struct BumpAlloc {
//     char *start = nullptr; // a one time modified pointer to store the beggining of the memory chain
//     char *current = nullptr;
//     char *end = nullptr;

//     size_t freeSpace() const {
//         return static_cast<size_t>(end - current);
//     }

//     void addSpace(void *mem, size_t size) {
//         if (start != nullptr) {
//             char * next_chunk = end;
//             current = reinterpret_cast<char*>(mem);
//             *(char**)next_chunk = (char*)current; // modify the prev chunk to point to the start of the new chunk
//             end = start + size - 8;
//         }
//         else {
//             start = reinterpret_cast<char*>(mem);
//             current = start;
//             end = start + size - 8;
//         }
//     }

//     template<typename T>
//     T* allocate() {
//         assert(freeSpace() >= sizeof(T));
//         T* ptr = reinterpret_cast<T*>(current);
//         current += sizeof(T);
//         return ptr;
//     }
// };

// level 1

    template <typename ChunkType> void* GlobalAllocator::allocate() {
        size_t SIZE = sizeof(ChunkType);

        void *mem = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (mem == MAP_FAILED) {
            perror("mmap");
        }

        // mandatory write to map to actuall memory
        int *arr = (int *)mem;
        arr[0] = 0;

        return mem;
    }


// [subtag]
// **********
// * Chucks *
// **********

// production chunks
// LargeChunk
struct LargeChunk {
    static constexpr size_t SIZE = (1 << 20) + 8; // 1MB // will have to add 8 here :(
    char data[SIZE];
};

// SmallChunk
struct SmallChunk {
    static constexpr size_t SIZE = 1 << 13; // or 8KB (that can fit 341 tuples + 1 pointer)
    char data[SIZE];
};

// testing chunks (verry small to test proper iterations)
// struct LargeChunk { // fits 4 small chunks  and one pointer to next
//     static constexpr size_t SIZE = 232; //104; 
//     char data[SIZE];
// };

// struct SmallChunk { // fits exactly 2 tuples and one pointer to next (bare minimum to check same chunk, next chunk and next list iteration)
//     static constexpr size_t SIZE = 56; //32; 
//     char data[SIZE];
// };



// **************************
// *                        *
// *   Supporting Modules   *
// *                        *
// **************************



// **************
// * Aggregator *
// **************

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
    aggregator::aggregator(int thr_count, int num_parts) : num_threads(thr_count), num_partitions(num_parts) {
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

    void * aggregator::reserve_module_memory_position(int id) {
        return (char*)results_mem + (id * num_partitions * sizeof(lvl3_info_node));
    }

    // store specific thread lvl2 list (start and end), by reusing lvl3_info_node
    void aggregator::collect_module_lvl2_info(int module_id, void *start, void *end) {
        void *lvl2_loc = (char*)lvl2_mem + (module_id * sizeof(lvl3_info_node));
        lvl3_info_node *node = (lvl3_info_node*)lvl2_loc;
        node->start = start;
        node->current = end;
    }

    // store the specific count for the specific thread in counts mem
    void aggregator::collect_module_counts_info(int module_id, int count_id, int count) {
        void *count_location = (char*)counts_mem + (module_id * num_partitions * sizeof(int)) + (count_id * sizeof(int));
        *(int*)count_location = count;
    }

    void aggregator::collect_module_info(void * memory_position, int lvl3_num, void * start, void * current) {
        lvl3_info_node * info_nodes = (lvl3_info_node *)memory_position;
        info_nodes[lvl3_num].start = start;
        info_nodes[lvl3_num].current = current;
    }

    int * aggregator::produce_results() {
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
    void * aggregator::give_partition_start(int partition_id) {
        // lvl3_info_node * 
        // results_mem + (partition_id * sizeof(lvl3_info_node))
        // return nullptr;
        return ((char*)results_mem) + (partition_id * sizeof(lvl3_info_node));
    }

    void aggregator::print_counts() {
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
    void aggregator::close() {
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
            while ((char*)end - (sizeof(LargeChunk) - 8) != start) {
                next = (char*)start + (sizeof(LargeChunk) - 8);
                start_next = *(LargeChunk**)next;
                munmap(start, sizeof(LargeChunk));
                start = start_next;
            }
        }

        munmap(lvl2_mem, num_threads * sizeof(lvl3_info_node));
    }

    // must ensure this is called after every component that uses the mmap'ed memory
    aggregator::~aggregator() {
        
    }



// the following two modules are used to iterate the consumed tuples after aggregation
// they provide a much simpler api for post proccess

// *************
// * Itterator *
// *************


//private:
    void lvl3_iterator::move_to_next() {


        // if the level3 array has not ended
        ptr = (char*)ptr + sizeof(tuple_t); 
        if (ptr != end) {
            // if there is space in the current chunk
            if (ptr != ((char*)curr_chunk_start + sizeof(SmallChunk) - 8)) {
                return;
            }

            // else move to next chunk
            SmallChunk *next = reinterpret_cast<SmallChunk*>((char*)curr_chunk_start + sizeof(SmallChunk) - 8);
            ptr = *(SmallChunk**)next;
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
    void lvl3_iterator::advance_lvl3_thread_array() {
        info_node_storage_ptr = (char*)info_node_storage_ptr + (num_partitions * sizeof(lvl3_info_node));
        lvl3_info_node *info = reinterpret_cast<lvl3_info_node*>(info_node_storage_ptr);
        start = info->start;
        curr_chunk_start = start;
        end = info->current;
        ptr = start;
        info_node_thread_num++;
    }

    void lvl3_iterator::init_iter(void * first_ptr) { // also used for reset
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

// public:
    lvl3_iterator::lvl3_iterator(void * first_ptr, int thread_count, int num_part) : info_node_storage_ptr(first_ptr), reset_save_ptr(first_ptr), num_threads(thread_count), num_partitions(num_part) {
        init_iter(first_ptr);
    }

    void * lvl3_iterator::get_ptr() {
        return this->ptr;
    }

    // cheater function: does not actually compare, but is used to end the range loop for an iterator using the done flag
    bool lvl3_iterator::operator!=(lvl3_iterator& dummy) {
        return !done;
    }

    lvl3_iterator& lvl3_iterator::operator++() {
        move_to_next();
        return *this;
    }

    tuple_t lvl3_iterator::operator*(){
        tuple_t *tup = reinterpret_cast<tuple_t*>(ptr);
        return *tup;
    }

    void lvl3_iterator::reset() {
        init_iter(reset_save_ptr);
    }


// *********
// * Range *
// *********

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
        // we don't care about having an actuall end iterator, since compare handles the end of an iterator.
        // this is only provided to have a fully working c++ range
        return source;
    }
};


//==============================
// *****************************
// *                           *
// *   Unchained Table Class   *
// *                           *
// *****************************
//==============================
// private:
    // credit to efthimi
    void Unchained_Hashtable::precalc_tags() { 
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

    void Unchained_Hashtable::post_process_build(uint64_t partition, uint64_t prev_count) {
        
        for (tuple_t tuple : Range(partition_tuples[partition])) {
            uint64_t slot = tuple.hash >> shift;
            directory[slot] += sizeof(tuple_t) << 16;
            directory[slot] |= compute_tag(tuple.hash);
        }
        
        uint64_t cur = (uint64_t)((tuple_t *)tuple_storage + prev_count);
        uint64_t k = 64 - shift;
        uint64_t start = (partition << k) / num_consume_partitions;
        uint64_t end = ((partition + 1) << k) / num_consume_partitions;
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

    void Unchained_Hashtable::worker_process(uint64_t partition, int *counts) {
        int total_counts = 0;
        for (int i = 0; i < partition; i++) {
            total_counts += counts[i];
        }
        post_process_build(partition, total_counts);
    }

    bool Unchained_Hashtable::could_contain(uint16_t entry, uint64_t hash) {
        uint16_t slot = ((uint32_t)hash) >> (32-11);
        uint16_t tag = tags[slot];
        return !(tag & ~entry);
    }

    // dummy produce to test
    // TODO: implement
    void Unchained_Hashtable::produce(tuple_t *tup, void (*func)(size_t)) {
        if (func == NULL) {
            std::cout << "produced tuple: key = " << tup->key << ", row = " << tup->row_id << std::endl;
        }
        else {
            func(tup->row_id);
        }
    }

    void Unchained_Hashtable::produce_matches(int32_t key, uint64_t slot, uint64_t entry, void (*func)(size_t)) {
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
                produce(cur, func);
            }
        }
    }

// public

    // both num_consume_partitions and num_directory_partitions MUST be powers of 2
    Unchained_Hashtable::Unchained_Hashtable(int num_thr, int partitions_consume, int partitions_dir) : num_threads(num_thr), num_consume_partitions(partitions_consume), num_dir_partitions(partitions_dir), aggr(num_thr, partitions_consume) {
        // shift = 60;
        shift = 64 - __builtin_ctzll(num_dir_partitions);
    }

    void Unchained_Hashtable::end_collection() {
        int * counts = aggr.produce_results();
        //16
        lvl3_iterator * iters = (lvl3_iterator*)malloc(num_consume_partitions*sizeof(lvl3_iterator));
        for (int i = 0; i < num_consume_partitions; i++) {
            iters[i] = lvl3_iterator(aggr.give_partition_start(i), num_threads, num_partitions);
        }
        
        tuple_storage_size = 0;
        for (int i = 0; i < num_consume_partitions; i++) {
            tuple_storage_size += counts[i];
        }
        
        
        // directory(std::make_unique<uint64_t[]>(1 << (64 - shift)))
        directory = std::make_unique<uint64_t[]>(1 << (64 - shift));
        
        partition_tuples = (lvl3_iterator*)malloc(num_consume_partitions*sizeof(lvl3_iterator));
        // partition_tuples = std::make_unique<lvl3_iterator[]>(num_partitions);
        for (int i = 0; i < num_consume_partitions; i++) {
            partition_tuples[i] = lvl3_iterator(aggr.give_partition_start(i), num_threads, num_partitions);
        }
        
        // mmap tuple storage
        size_t ts_bytes = tuple_storage_size * sizeof(tuple_t);
        if (ts_bytes == 0) {
            // Avoid EINVAL: allocate minimal storage
            ts_bytes = sizeof(tuple_t);
        }
        void *mem = mmap(NULL, ts_bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem == MAP_FAILED) {
            perror("mmap tuple_storage");
            throw std::runtime_error("Failed to allocate tuple storage");
        }
        int *arr = (int*)mem;
        arr[0] = 0;
        tuple_storage = mem;
        
        
        precalc_tags();
        
        // // threadable
        // int total_counts = 0;
        // for (int i = 0; i < num_consume_partitions; i++) {
        //     post_process_build(i, total_counts);
        //     total_counts += counts[i];
        // }

        std::vector<std::thread> thr(num_consume_partitions);
        for (int i = 0; i < num_consume_partitions; i++) {
            thr[i] = std::thread(&Unchained_Hashtable::worker_process, this, i, counts);
        }

        for (int i = 0; i < num_consume_partitions; i++) {
            thr[i].join();
        }

        free(counts);
        free(iters);
        free(partition_tuples);

        aggr.close();
    }

    void Unchained_Hashtable::lookup(int32_t key, uint64_t hash) {
        uint64_t slot = hash >> shift;
        uint64_t entry = directory[slot];
        if (!could_contain((uint16_t)entry, hash)) {
            return;
        }
        produce_matches(key, slot, entry, NULL);
    }

    void Unchained_Hashtable::lookup(int32_t key, void (*func)(size_t)) {
        uint64_t hash = hash32(key, 0);
        uint64_t slot = hash >> shift;
        uint64_t entry = directory[slot];
        if (!could_contain((uint16_t)entry, hash)) {
            return;
        }
        produce_matches(key, slot, entry, func);
    }

    uint16_t Unchained_Hashtable::compute_tag(uint64_t hash) {
        uint16_t slot = ((uint32_t)hash >> (32 - 11));
        return tags[slot];
    }

    int Unchained_Hashtable::get_num_partitions() {
        return num_partitions;
    }

    Unchained_Hashtable::~Unchained_Hashtable() {
        size_t ts_bytes = tuple_storage_size * sizeof(tuple_t);
        if (ts_bytes == 0) ts_bytes = sizeof(tuple_t);
        if (tuple_storage) {
            munmap(tuple_storage, ts_bytes);
        }
    }
// };



// The following module is used to consume modules within threads, so it will have to be exposed

// ****************
// *              *
// *   Consumer   *
// *              *
// ****************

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


    // consume_module(GlobalAllocator lvl1, aggregator& aggr, int thr_rank, int num = 16) : level1(lvl1), aggr(aggr), num_partitions(num), level3(std::make_unique<BumpAlloc[]>(num)), counts(std::make_unique<size_t[]>(num)), module_id(thr_rank) {
    //     // std::cout << "constructing" << std::endl;
    //     for (int i = 0; i < num_partitions; i++) {
    //         counts[i] = 0;
    //     }
    //     memory_position = aggr.reserve_module_memory_position(module_id);
    // }

    consume_module::consume_module(Unchained_Hashtable &ht, int thr_rank) : level1(ht.level1), aggr(ht.aggr), num_partitions(ht.get_num_partitions()), level3(std::make_unique<BumpAlloc[]>(ht.get_num_partitions())), counts(std::make_unique<size_t[]>(ht.get_num_partitions())), module_id(thr_rank) {
        for (int i = 0; i < num_partitions; i++) {
            counts[i] = 0;
        }
        memory_position = aggr.reserve_module_memory_position(module_id);
    }

    void consume_module::consume(tuple_t tuple) {
        int patrition_bits = 64 - __builtin_ctzll(num_partitions); // change to log as written in paper // this is the shift (note, the shift could actually be different)
        uint64_t pos = tuple.hash >> patrition_bits; // shift by 60 for num_partitions = 16: 4bits

        if (level3[pos].freeSpace() < sizeof(tuple_t)) {
            if (level2.freeSpace() < sizeof(SmallChunk)) {
                level2.addSpace(level1.allocate<LargeChunk>(), sizeof(LargeChunk));
            }
            level3[pos].addSpace(level2.allocate<SmallChunk>(), sizeof(SmallChunk));
        }
        *level3[pos].template allocate<tuple_t>() = tuple;
        counts[pos]++;
    }

    // debugg function
    void consume_module::print_info() {
        std::cout << "consumer id for info: " << module_id << std::endl;
        for (int i = 0; i < num_partitions; i++) {
            std::cout << "partition " << i << " has " << counts[i] << " tuples." << std::endl;
        }
    }

    void consume_module::close() {
        for (int i = 0; i < num_partitions; i++) {
            aggr.collect_module_info(memory_position, i, level3[i].start, level3[i].current);
            aggr.collect_module_counts_info(module_id, i, counts[i]);
        }
        aggr.collect_module_lvl2_info(module_id, level2.start, level2.end); 
    }

    consume_module::~consume_module() {
        // std::cout << "destructing" << std::endl;
    }
