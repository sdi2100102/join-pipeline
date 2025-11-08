#ifdef USE_ROBIN
#include "hash/RobinHash.hpp"
#elif defined(USE_HOPSCOTCH)
#include "hash/HopscotchHash.hpp"
#elif defined(USE_CUCKOO)
#include "hash/CuckooHash.hpp"
#else
#include "hash/STLHash.hpp"
#endif

int main(void)
{
	size_t entries = 1e7;

	// fill hash table
	MyHash<size_t, size_t> hash_table;
	for (size_t i = 0; i < entries; i++)
	{
		hash_table.emplace(i, i);
	}

	// find entries
	for (size_t i = 0; i < entries; i++)
	{
		if (*(hash_table.find(i).second) != i)
			return -1;
	}

	return 0;
}
