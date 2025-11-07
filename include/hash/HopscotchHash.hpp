#pragma once
#include <table.h>
#include <unordered_map>
#include <utility>
#include <stdio.h>
#include <iostream>
#include <fstream>
#include <deque>
#include <iomanip>
#include <sstream>
#include <bitset>

#define DEBUG false
#define DEBUG_DUMP_TABLE false
#define DUMP_PATH "debug/dump"
#define LOCAL_WIDTH 5

/* Wrapper for STL unordered map. Temporary placeholder */
template <typename K, typename V>
class MyHash
{
private:
	struct Bucket;
	using map_t = std::vector<Bucket>;
	using TempIterator = typename std::unordered_map<K, V>::iterator; // TODO: remove
	using Iterator = typename map_t::iterator;
	using Key = K;
	using Value = V;

	size_t table_size = 1ull << 22; // ~4 million
	// size_t table_size = 1ull << 6; // TODO: REMOVE
	std::hash<K> hasher;
	map_t hash_table;
	std::deque<Value> value_pool;
	static constexpr size_t neighborhood_size = 32;

	std::ofstream dump;

	struct Bucket
	{
		Key key{};
		Value *ptrValue{nullptr};
		bool is_occupied{false};
		uint32_t hop_info{0};
	};

	size_t wraparound(size_t index)
	{
		return index & (table_size - 1); // wraps around end of table
	}

	size_t distance(Iterator home_bucket, Iterator free_bucket)
	{
		return wraparound(free_bucket - home_bucket + table_size);
	}

	void place_in_bucket(Iterator free_bucket, Iterator home_bucket, Key key, Value *ptrValue)
	{
		free_bucket->key = key;
		free_bucket->ptrValue = ptrValue;
		free_bucket->is_occupied = true;
		home_bucket->hop_info |= 1u << distance(home_bucket, free_bucket);

		if (DEBUG)
			print_local(free_bucket, home_bucket);
	}

	Iterator index_to_itr(size_t index)
	{
		return hash_table.begin() + index;
	}

	size_t itr_to_index(Iterator itr)
	{
		return itr - hash_table.begin();
	}

	Iterator home_of_idx(size_t index)
	{
		Iterator bucket = index_to_itr(index);
		return index_to_itr(wraparound(hasher(bucket->key)));
	}

	void print_table()
	{
		dump << "Complete table:" << std::endl;

		// fixed column widths for aligned output
		const int W_IDX = 6;
		const int W_KEY = 8;
		const int W_VALP = 18;
		const int W_OCPD = 6;
		dump << std::left << std::setw(W_IDX) << "idx" << '\t'
			 << std::setw(W_KEY) << "key" << '\t'
			 << std::setw(W_VALP) << "valP" << '\t'
			 << std::setw(W_OCPD) << "ocpd" << '\t'
			 << "bitmap" << std::endl;

		for (Iterator itr = hash_table.begin(); itr != hash_table.end(); ++itr)
		{
			std::ostringstream ss;
			if (itr->ptrValue)
				ss << itr->ptrValue;
			std::string ptrs = itr->ptrValue ? ss.str() : std::string("0");

			dump << std::right << std::setw(W_IDX - 1) << itr_to_index(itr) << ":\t";
			dump << std::left << std::setw(W_KEY) << itr->key << '\t';
			dump << std::setw(W_VALP) << ptrs << '\t';
			dump << std::setw(W_OCPD) << itr->is_occupied << '\t';
			dump << std::bitset<32>(itr->hop_info) << '\t' << std::endl;
		}
	}

	void print_local(Iterator free_bucket, Iterator home_bucket)
	{
		// use same column widths and clamp bounds to avoid iterator under/overflow
		const int W_IDX = 6;
		const int W_KEY = 8;
		const int W_VALP = 18;
		const int W_OCPD = 6;
		dump << std::left << std::setw(W_IDX) << "idx" << '\t'
			 << std::setw(W_KEY) << "key" << '\t'
			 << std::setw(W_VALP) << "valP" << '\t'
			 << std::setw(W_OCPD) << "ocpd" << '\t'
			 << "bitmap" << std::endl;

		size_t free_idx = itr_to_index(free_bucket);
		size_t start = (free_idx < LOCAL_WIDTH) ? 0 : free_idx - LOCAL_WIDTH;
		size_t end = std::min(free_idx + LOCAL_WIDTH, table_size - 1);

		for (size_t i = start; i <= end; ++i)
		{
			Iterator itr = index_to_itr(i);
			std::ostringstream ss;
			if (itr->ptrValue)
				ss << itr->ptrValue;
			std::string ptrs = itr->ptrValue ? ss.str() : std::string("0");

			dump << std::right << std::setw(W_IDX - 1) << i << ":\t";
			dump << std::left << std::setw(W_KEY) << itr->key << '\t';
			dump << std::setw(W_VALP) << ptrs << '\t';
			dump << std::setw(W_OCPD) << itr->is_occupied << '\t';
			dump << std::bitset<32>(itr->hop_info) << '\t' << std::endl;
		}
	}

	Iterator linear_probe(Iterator home_bucket, Key key)
	{
		size_t idx = itr_to_index(home_bucket);
		for (size_t i = 1; i < table_size; ++i)
		{
			Iterator candidate = index_to_itr(wraparound(idx + i));
			if (!candidate->is_occupied)
			{
				return candidate;
			}
		}
		return hash_table.end(); // table full
	}

	void move_to_free_bucket(Iterator original_bucket, Iterator free_bucket)
	{
		// Skip if original bucket is not occupied
		if (!original_bucket->is_occupied)
			return;

		// Update hop info
		Iterator home_bucket = home_of_idx(itr_to_index(original_bucket));
		size_t dist_to_original = distance(home_bucket, original_bucket);
		size_t dist_to_free = distance(home_bucket, free_bucket);
		home_bucket->hop_info &= ~(1u << dist_to_original); // unset original bucket's bit
		home_bucket->hop_info |= (1u << dist_to_free);		// set free bucket's bit

		// Replace free bucket
		free_bucket->key = original_bucket->key;
		free_bucket->ptrValue = original_bucket->ptrValue;
		free_bucket->is_occupied = true;
		original_bucket->is_occupied = false;
	}

	Iterator acquire_free_bucket(Iterator home_bucket, Iterator free_bucket)
	{
		dump << "free-home" << distance(home_bucket, free_bucket) << std::endl;
		while (distance(home_bucket, free_bucket) >= neighborhood_size)
		{
			size_t home_idx = itr_to_index(home_bucket);
			size_t free_idx = itr_to_index(free_bucket);
			bool found_candidate = false;
			// Use signed integers to avoid unsigned underflow
			for (int offset = 1; offset < neighborhood_size; offset++)
			{
				size_t candidate_idx = wraparound(free_idx - offset);
				Iterator candidate = index_to_itr(candidate_idx);
				if (!candidate->is_occupied)
					continue; // skip empty buckets

				Iterator home_of_candidate = home_of_idx(candidate_idx);
				size_t free_to_candidate_home_dist = distance(home_of_candidate, free_bucket);
				if (free_to_candidate_home_dist < neighborhood_size)
				{
					move_to_free_bucket(index_to_itr(candidate_idx), index_to_itr(free_idx));
					free_bucket = index_to_itr(candidate_idx);
					found_candidate = true;
					break;
				}
			}
			if (!found_candidate)
			{
				return hash_table.end(); // free bucket can't be moved within neighborhood
			}
		}

		return free_bucket;
	}

	void *emplace_existing_value(const Key &key, Value *ptrValue)
	{

		// Insert to free home bucket
		Iterator home_bucket = index_to_itr(wraparound(hasher(key)));
		if (!home_bucket->is_occupied)
		{
			place_in_bucket(home_bucket, home_bucket, key, ptrValue);
			return nullptr;
		}

		// Insert to next free bucket within neighborhood
		Iterator free_bucket = linear_probe(home_bucket, key);
		if (free_bucket == hash_table.end())
		{
			resize(); // no free slot found. table full
			return emplace_existing_value(key, ptrValue);
			return nullptr; // TODO: remove
		}
		if (!free_bucket->is_occupied && distance(home_bucket, free_bucket) < neighborhood_size)
		{
			place_in_bucket(free_bucket, home_bucket, key, ptrValue);
			return nullptr;
		}

		// Bring free bucket within neighborhood
		free_bucket = acquire_free_bucket(home_bucket, free_bucket);
		if (free_bucket != hash_table.end())
		{
			place_in_bucket(free_bucket, home_bucket, key, ptrValue);
		}
		else
		{
			resize(); // free bucket can't be moved within neighborhood
			return emplace_existing_value(key, ptrValue);
			return nullptr; // TODO: remove
		}

		return nullptr;
	}

	void resize()
	{
		if (DEBUG)
			dump << "Resized to: " << table_size * 2 << std::endl;

		map_t old_hash_table = std::move(hash_table);
		hash_table = map_t(table_size * 2);
		table_size *= 2;
		for (Iterator itr = old_hash_table.begin(); itr != old_hash_table.end(); itr++)
		{
			if (itr->is_occupied)
			{
				emplace_existing_value(itr->key, itr->ptrValue);
			}
		}
		old_hash_table.clear();
	}

public:
	MyHash() : hash_table(table_size)
	{
		if (DEBUG)
		{
			dump.open(std::string(DUMP_PATH) + "_" + std::to_string(rand()), std::ios::trunc);
		}
	}

	MyHash(const MyHash &) = default;
	MyHash(MyHash &&) noexcept = default;
	MyHash &operator=(const MyHash &) = default;
	MyHash &operator=(MyHash &&) noexcept = default;

	~MyHash()
	{
		if (DEBUG_DUMP_TABLE)
			print_table();
	}

	// emplace: insert a value and keep pointer stable in value_pool
	void *emplace(const Key &key, const Value &value)
	{
		// Add to value pool
		value_pool.push_back(value);
		Value *ptrValue = &value_pool.back();

		return emplace_existing_value(key, ptrValue);
	}

	// find returns pointer to stored key and pointer to mapped value (or nulls)
	std::pair<const K *, V *> find(const K &key)
	{

		Iterator home_bucket = index_to_itr(wraparound(hasher(key)));
		if (home_bucket->is_occupied && home_bucket->key == key)
			return std::pair<const K *, V *>(&home_bucket->key, home_bucket->ptrValue);

		uint32_t hop = home_bucket->hop_info;
		for (uint32_t bit = 0; bit < 32; ++bit)
		{
			if (hop & (1u << bit))
			{
				size_t candidate_idx = wraparound(itr_to_index(home_bucket) + bit);
				Iterator candidate = index_to_itr(candidate_idx);
				if (candidate->is_occupied && candidate->key == key)
				{
					return std::pair<const K *, V *>(&candidate->key, candidate->ptrValue);
				}
			}
		}
		return std::pair<const K *, V *>(nullptr, nullptr);
	}

	std::pair<const K *, V *> end()
	{
		return std::pair<const K *, V *>(nullptr, nullptr);
	}
};