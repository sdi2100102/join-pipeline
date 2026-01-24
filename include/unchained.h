#include <vector>

#include <tbb/concurrent_unordered_map.h> // TODO: remove

#include <nmmintrin.h> // compile with -msse4.2 flag
#include <cassert>

#include <iostream>

// paper defined crc32 based hash function
inline uint64_t hash32(int32_t key, uint32_t seed) {
	uint64_t k = 0x8648DBDB; // paper defined mixing constant
	uint32_t crc = _mm_crc32_u32(seed, key);
	return crc * ((k << 32) + 2);
}

struct tuple_t {
    int32_t key;
    uint64_t hash;
    size_t row_id;
};

// struct UnchainedHashTable
// {

    // void consume(tuple_t tuple)
    // {
    // }

    // void aggregate_tuples()
    // {
    // }

    // void post_process_build(size_t partition_num, size_t prev_count)
    // {
    // }

// };

struct GlobalAllocator {
    template <typename ChunkType> void* allocate();
};

class aggregator {
private:
    void * results_mem; // this will store all results arrays from consume modules
    void * counts_mem;
    void * lvl2_mem;
    int num_threads;
    int num_partitions;
public:
    aggregator(int thr_count, int num_parts);
    void * reserve_module_memory_position(int id);
    void collect_module_lvl2_info(int module_id, void *start, void *end);
    void collect_module_counts_info(int module_id, int count_id, int count);
    void collect_module_info(void * memory_position, int lvl3_num, void * start, void * current);
    int * produce_results();
    void * give_partition_start(int partition_id);
    void print_counts();
    void close();
    ~aggregator();
};


class lvl3_iterator {
private:
    void * info_node_storage_ptr;
    void * reset_save_ptr;
    int info_node_thread_num;
    int num_threads;
    int num_partitions;

    void * start;
    void * curr_chunk_start;
    void * end;
    void * ptr;

    bool done;

    void move_to_next();
    void advance_lvl3_thread_array();
    void init_iter(void*);
public:
    lvl3_iterator(void *, int, int);
    void * get_ptr();
    bool operator!=(lvl3_iterator&);
    lvl3_iterator& operator++();
    tuple_t operator*();
    void reset();
};

class Unchained_Hashtable {
private:
    int num_threads;
    int num_consume_partitions;
    int num_dir_partitions;

    uint64_t shift;
    std::unique_ptr<uint64_t[]> directory;
    lvl3_iterator * partition_tuples;
    size_t tuple_storage_size;
    void * tuple_storage;

    uint16_t tags[1 << 11]; // Precalculated 4 bit Bloom filter tags
    void precalc_tags();
    void post_process_build(uint64_t, uint64_t);
    void worker_process(uint64_t, int*);
    bool could_contain(uint16_t, uint64_t);
    void produce(tuple_t*,void (*func)(size_t));
    void produce_matches(int32_t, uint64_t, uint64_t,void (*func)(size_t));
public:
    GlobalAllocator level1;
    aggregator aggr;
    Unchained_Hashtable(int num_thr, int partitions_consume, int partitions_dir);
    void end_collection();
    void lookup(int32_t key, uint64_t hash);
    void lookup(int32_t key, void (*func)(size_t));
    uint16_t compute_tag(uint64_t);
    int get_num_partitions();
    ~Unchained_Hashtable();
};

// Thread local allocators (lvl2 and lvl3)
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
            // std::cout << "storing next chunk: " << (char*)next_chunk << " on: " << (char*)end << std::endl;
            end = current + size - 8;
        }
        else {
            start = reinterpret_cast<char*>(mem);
            current = start;
            end = start + size - 8;
        }
    }

    template<typename T>
    T* allocate() {
        assert(freeSpace() >= sizeof(T));
        T* ptr = reinterpret_cast<T*>(current);
        current += sizeof(T);
        return ptr;
    }
};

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
    consume_module(Unchained_Hashtable &ht, int thr_rank);
    void consume(tuple_t tuple);
    void print_info();
    void close();
    ~consume_module();
};