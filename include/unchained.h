#include <vector>

#include <tbb/concurrent_unordered_map.h> // TODO: remove

#include <nmmintrin.h> // compile with -msse4.2 flag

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

struct UnchainedHashTable
{

    void consume(tuple_t tuple)
    {
    }

    void aggregate_tuples()
    {
    }

    void post_process_build(size_t partition_num, size_t prev_count)
    {
    }

};