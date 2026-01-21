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
            printf("storing next ptr on: %p\n", end);
            printf("for sanity: next_chunk= %p, current= %p\n", next_chunk, current);
            end = start + size - 8;
        }
        else {
            start = reinterpret_cast<char*>(mem);
            current = start;
            end = start + size - 8;
        }
        printf("bump: %ld %p %p\n", size-8, current, end);
        // current = static_cast<char*>(mem);
        // end = current + size;
    }

    template<typename T>
    T* allocate() {
        assert(freeSpace() >= sizeof(T));
        T* ptr = reinterpret_cast<T*>(current);
        current += sizeof(T);
        // std::cout << "returning ptr" << std::endl;
        std::cout << "stored " << sizeof(T) << " on: " << ptr << std::endl; 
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


// TODO
// collect level 2 start and end pointers for dealoc (merge to one big list)
// collect level 3 info: 
//      for each lvl3: start, end, current. (How do i store these?)
//      (i like this more, but i might have to malloc nodes for it)
//      (i also thing this will make later iterator class easier to implement)
//  OR: merge lvl3's from each thread? 
// collect and add counts

// maybe something like this:
// This is only used as a cast for memory positions
struct lvl3_info_node {
    void * start;
    // void * end; // actually might not need the end pointer if the usefull end is the current.
    void * current;
};
// combined with arrays of this type of struct, one for each lvl3 in a single thread.
// result would be something like:
//    lvl3_info_node ** tuple_storage; // array of arrays
// don't know if i can make this itteratable
// another class? (too many classes mayhaps)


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
    aggregator() {
        std::cout << "aggregator constructing" << std::endl;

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
        // todo
        // > lock
        // > store next available position
        // > shift next available by num_partitions*sizeof(lvl3_info_node)
        // > unlock
        // > return stored
        // -> if next available is already at end, write error message
        // return results_mem; // nullptr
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
        // todo
        // store [info] node on [memory_position] (start of threads memory slot) shifted by [lvl3_num] number of info sizes
        lvl3_info_node * info_nodes = (lvl3_info_node *)memory_position;
        // TODO: change the following two commands to a pointer shift
        info_nodes[lvl3_num].start = start;
        info_nodes[lvl3_num].current = current;
    }

    void produce_results() {
        // template to remember to implement
    }

    // for testing
    void * give_partition_start(int partition_id = 0) {
        // lvl3_info_node * 
        // results_mem + (partition_id * sizeof(lvl3_info_node))
        // return nullptr;
        return ((char*)results_mem) + (partition_id * sizeof(lvl3_info_node));
    }

    ~aggregator() {
        // probably nothing 
        // OR: free the memory chain of lvl2 chunks (DO NOT, this will break the results)
    }
};



// -> personal impl notes (to be removed) <-
// thread ready?
// if done correctly, each thread can just create a consume_module
// (and call aggregator after killing the module)
// (aggregator will have to be global) (perhaps part of the hash table class)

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
    // BumpAlloc level3[3];
    std::unique_ptr<BumpAlloc[]> level3;
    // size_t counts[3];
    std::unique_ptr<size_t[]> counts;
    int num_partitions;
    void * memory_position; // start of memory slot on aggregator. TODO: handle reservation
    aggregator &aggr;

    int module_id; // thread rank
public:
    // should i declare the lvl1 and aggr parameters as refs here? 
    consume_module(GlobalAllocator lvl1, aggregator aggr, int thr_rank, int num = 16) : level1(lvl1), aggr(aggr), num_partitions(num), level3(std::make_unique<BumpAlloc[]>(num)), counts(std::make_unique<size_t[]>(num)), module_id(thr_rank) {
        std::cout << "constructing" << std::endl;
        for (int i = 0; i < num_partitions; i++) {
            counts[i] = 0;
        }
        memory_position = aggr.reserve_module_memory_position(module_id);
    }

    void consume(tuple_t tuple) {
        int patrition_bits = 64 - __builtin_ctzll(num_partitions); // change to log as written in paper
        uint64_t pos = tuple.hash >> patrition_bits;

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
        // std::cout << "to be implemented" << std::endl;
        for (int i = 0; i < num_partitions; i++) {
            std::cout << "partition " << i << " has " << counts[i] << " tuples." << std::endl;
        }
    }

    // consume_module_info close() {
    void close() {
        // consume_module_info info;
        // info.start = nullptr;

        // std::cout << "consume module closer started" << std::endl;
        for (int i = 0; i < num_partitions; i++) {
            aggr.collect_module_info(memory_position, i, level3[i].start, level3[i].current);
            aggr.collect_module_counts_info(module_id, i, counts[i]);
        }
        aggr.collect_module_lvl2_info(module_id, level2.start, level2.end); 
        // std::cout << "consume module closer finished" << std::endl;
        // return info;
    }

    ~consume_module() {
        std::cout << "destructing" << std::endl;
    }
};



class lvl3_iterator {
private:
    void * info_node_storage_ptr;
    int info_node_thread_num;
    int num_threads;

    void * start;
    void * curr_chunk_start;
    void * end;
    void * ptr;

    bool done;

    void move_to_next() {
        std::cout << "entered move to next" << std::endl;
        // TODO

        // if the level3 array has not ended
        printf("curr pointer is: %p\n", ptr);
        ptr = (char*)ptr + sizeof(tuple_t); // CHECK!
        if (ptr != end) {
            std::cout << "entered same array if" << std::endl;
            // if there is space in the current chunk
            if (ptr != ((char*)curr_chunk_start + sizeof(ChunkB) - 8)) { // maybe [- sizeof(tuple_t)] ?
                std::cout << "in same chunk" << std::endl;
                // ptr = (char*)ptr + sizeof(tuple_t); // CHECK!
                return;
            }

            // else move to next chunk
            std::cout << "moving to next chunk" << std::endl;
            ChunkB *next = reinterpret_cast<ChunkB*>((char*)curr_chunk_start + sizeof(ChunkB) - 8);
            printf("attempting to retrieve pointer from address: %p\n", next);
            ptr = *(ChunkB**)next; // is this correct?
            printf("new pointer is: %p\n", ptr);
            curr_chunk_start = ptr;
            return;
        }

        // else move to next level3 array (for level3 of the same index)
        if (info_node_thread_num != num_threads-1) {
            std::cout << "entered change array if" << std::endl;

            info_node_storage_ptr = (char*)info_node_storage_ptr + (num_partitions * sizeof(lvl3_info_node));
            lvl3_info_node *info = reinterpret_cast<lvl3_info_node*>(info_node_storage_ptr);
            start = info->start;
            curr_chunk_start = start;
            end = info->current;
            ptr = start;
            info_node_thread_num++;
            return;
        }   

        std::cout << "got out of implemented ifs" << std::endl;
        done = true;
    }

public:
    lvl3_iterator(void * first_ptr, int thread_count=2) : info_node_storage_ptr(first_ptr), num_threads(thread_count) {
        info_node_thread_num = 0;
        lvl3_info_node *info = reinterpret_cast<lvl3_info_node*>(first_ptr);
        start = info->start;
        curr_chunk_start = start;
        end = info->current;
        ptr = start;
        done = false;
    }

    // // cursed function
    // lvl3_iterator produce_last() {
    //     lvl3_iterator last(info_node_storage_ptr, num_threads);
    //     last.info_node_storage_ptr = (char*)last.info_node_storage_ptr + (num_threads-1)*(num_partitions*sizeof(lvl3_info_node)); // maybe???
    //     lvl3_info_node *info = reinterpret_cast<lvl3_info_node*>(info_node_storage_ptr);
    //     last.ptr = info->current;
    //     return last;
    // }

    void * get_ptr() {
        return this->ptr;
    }

    // bool operator==(lvl3_iterator& compare) {
    //     return this->ptr == compare.get_ptr();
    // }

    // bool operator!=(lvl3_iterator& compare) {
    //     return this->ptr != compare.get_ptr();
    // }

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

    // TODO: begin and end
    // ^ might be necessary to use a for each loop
};

class Range{
private:
    lvl3_iterator source;
    // lvl3_iterator& end;
public:
    Range(const lvl3_iterator source) : source(source) {
    }

    lvl3_iterator begin() {
        return source;
    }

    lvl3_iterator end() {
        // return source.produce_last();
        return source;
    }
};







// *******************
// *                 *
// *   Testing Env   *
// *                 *
// *******************


// ==== First Test ====
// int main() {
//     // size_t size = 4096;
//     size_t size = sizeof(tuple_t) + sizeof(void*);

//     void *mem = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

//     if (mem == MAP_FAILED) {
//         perror("mmap");
//         return 1;
//     }

//     // int *arr = (int *)mem;
//     // arr[0] = 42;
//     // arr[1] = 99;

//     // printf("%d %d\n", arr[0], arr[1]);

//     tuple_t tupl;
//     tupl.hash = 0;
//     tupl.key = 1;
//     tupl.row_id = 2;

//     tuple_t *tuples = (tuple_t*)mem;
//     tuples[0] = tupl;
//     char* point = (char*)(mem) + (size - sizeof(char*));
    
//     char str[] = "hello";
//     point = str;

//     tuple_t tst = tuples[0];
//     printf("%ld %d %ld\n", tst.hash, tst.key, tst.row_id);

//     printf("%s\n", point);

//     munmap(mem, size);
    
//     // std::cout << "size: " << sizeof(LargeChunk) << std::endl;
//     GlobalAllocator lvl1;
//     lvl1.allocate<LargeChunk>();
//     return 0;
// }

tuple_t gen_tup(int32_t key) {
    tuple_t tupl;
    tupl.hash = 0;
    tupl.row_id = 0;
    tupl.key = key;
    return tupl;
}

// ==== Second Test ====
// int main() {
//     // std::cout << sizeof(tuple_t) << std::endl;
//     GlobalAllocator level1;
//     BumpAlloc level2;
//     BumpAlloc level3[3];
//     size_t counts[3];

//     for (int tups = 0; tups < 2; tups++) {
//         for (int i = 0; i < 3; i++) {
//             if (level3[i].freeSpace() < sizeof(tuple_t)) {
//                 // std::cout << "entered" << std::endl;
//                 if (level2.freeSpace() < sizeof(ChunkB)) {
//                     level2.addSpace(level1.allocate<ChunkA>(), sizeof(ChunkA));
//                 }
//                 level3[i].addSpace(level2.allocate<ChunkB>(), sizeof(ChunkB));
//             }
//             tuple_t tup = gen_tup(i);
//             // std::cout << "out of ifs" << std::endl;
//             *level3[i].template allocate<tuple_t>() = tup;
//             // std::cout << "inserted" << std::endl;
//             counts[i]++;
//             // std::cout << "hi" << std::endl;
//         }
//         // std::cout << "hi" << std::endl;
//     }



//     // reader portion:
//     char* start = level2.start;
//     char* current = level2.start;
//     char* end = level2.current;
//     printf("\nbegin: %p, end: %p \n", start, end);
//     // while (current != end) {
//     //     if (current - start == sizeof(ChunkA)) {
//     //         start = (char*) current;
//     //         current = start;
//     //     }
//     //     tuple_t * tup = (tuple_t*)current;
//     //     std::cout << tup->key << std::endl;
//     //     current += sizeof(tuple_t);
//     // }

// }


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

// ==== Third Test ====
// int main() {
//     GlobalAllocator level1;
//     aggregator aggr;

//     consume_module module(level1, aggr);

//     module.consume(gen_tup(1));
//     module.consume(gen_tup(2));
//     module.consume(gen_tup(3));
//     module.consume(gen_tup(4));
//     module.consume(gen_tup(5));
//     module.print_info();


//     // consume_module consumer(level1, num_partitions);

//     // // simulate consuming tuples
//     // for (int i = 0; i < 500; i++) {
//     //     tuple_t tup = gen_tup(i);
//     //     consumer.consume(tup);
//     // }

//     // consume_module_info info = consumer.close();

//     // aggregator agg;
//     // agg.collect_module_info(info);
//     // agg.produce_results();

//     return 0;
// }

tuple_t gen_tup_2(int32_t key, size_t row_id) {
    tuple_t tup;
    tup.key = key;
    tup.row_id = row_id;
    tup.hash = hash32(key, 0);
    std::cout << "key: " << key << ", hash: " << tup.hash << std::endl;
    return tup;
}

// ==== Fourth Test ====
// int main() {
//     verifier ver(16);

//     ver.consume(gen_tup_2(0, 0));
//     std::cout << std::endl;
//     ver.consume(gen_tup_2(1, 1));
//     std::cout << std::endl;
//     ver.consume(gen_tup_2(2, 2));

//     ver.state();

// }


// // ==== Fifth Test ====
// int main() {
//     GlobalAllocator level1;
//     aggregator aggr;

//     consume_module module(level1, aggr, 0);
    
//     module.consume(gen_tup_2(1,1));
//     module.consume(gen_tup_2(2,2));
//     module.consume(gen_tup_2(0,3));
//     module.consume(gen_tup_2(0,4));
//     module.print_info();

//     module.close();

//     void * iter_ptr = aggr.give_partition_start(0);

//     lvl3_iterator iter(iter_ptr);

//     // tuple_t test_tup;
//     // test_tup = *iter;

//     // std::cout << "TEST RES: key= " << test_tup.key << ", row id= " << test_tup.row_id << std::endl;

//     // ++iter;
//     // test_tup = *iter;
//     // std::cout << "TEST RES 2: key= " << test_tup.key << ", row id= " << test_tup.row_id << std::endl;

//     // void * iter_ptr2 = aggr.give_partition_start(3);
//     // lvl3_iterator iter2(iter_ptr2);
//     // test_tup = *iter2;
//     // std::cout << "testing partition 3: key= " << test_tup.key << ", row id= " << test_tup.row_id << std::endl;

//     // void * iter_ptr3 = aggr.give_partition_start(7);
//     // lvl3_iterator iter3(iter_ptr3);
//     // test_tup = *iter3;
//     // std::cout << "testing partition 7: key= " << test_tup.key << ", row id= " << test_tup.row_id << std::endl;

//     for (auto it : Range(iter)) {
//         tuple_t test_tup = it;
//         std::cout << "key= " << test_tup.key << " row= " << test_tup.row_id << std::endl;
//     }

// }

// // ==== Sixth Test (with threads) ====
// void func(int rank) {
//     std::cout << "thread with rank: " << rank << std::endl;
// }

// int main() {
//     std::thread t1(func, 0);
//     std::thread t2(func, 1);

//     t1.join();
//     t2.join();

//     std::cout << "done" << std::endl;
// }

// ==== Seventh Test ====
void func(int rank, tuple_t* tup_list, int tup_list_size, GlobalAllocator& level1, aggregator& aggr) {
    consume_module module(level1, aggr, rank);
 
    for (int i = 0; i < tup_list_size; i++) {
        module.consume(tup_list[i]);
    }

    // module.print_info();

    module.close();
}

int main() {
    tuple_t* l1 = (tuple_t*)malloc(2*sizeof(tuple_t));
    l1[0] = gen_tup_2(0, 1);
    l1[1] = gen_tup_2(0, 2);

    tuple_t* l2 = (tuple_t*)malloc(2*sizeof(tuple_t));
    l2[0] = gen_tup_2(0, 3);
    l2[1] = gen_tup_2(0, 4);

    GlobalAllocator level1;
    aggregator aggr;

    std::thread t1(func, 0, l1, 2, std::ref(level1), std::ref(aggr)); // std::ref is necessary when passing references, but should not be needed on final ver
    std::thread t2(func, 1, l2, 2, std::ref(level1), std::ref(aggr));

    t1.join();
    t2.join();

    void * iter_ptr = aggr.give_partition_start(0);
    lvl3_iterator iter(iter_ptr);
    for (auto it : Range(iter)) {
        tuple_t test_tup = it;
        std::cout << "key= " << test_tup.key << " row= " << test_tup.row_id << std::endl;
    }
}