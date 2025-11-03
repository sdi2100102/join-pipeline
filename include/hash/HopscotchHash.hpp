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
#define DUMP_PATH "debug/dump"
#define LOCAL_WIDTH 5

/* Wrapper for STL unordered map. Temporary placeholder */
template <typename K, typename V>
class MyHash {
private:
	struct Bucket;
	using map_t = std::vector<Bucket>;
	using TempIterator = typename std::unordered_map<K, V>::iterator; // TODO: remove
	using Iterator = typename map_t::iterator;
	using Key = K;
	using Value = V;

	static constexpr size_t table_size = 1ull << 22; // ~4 million 
	// static constexpr size_t table_size = 1ull << 3; // TODO: remove
	std::hash<K> hasher;
	map_t hash_table;
	std::deque<Value> value_pool;

	std::ofstream dump;

	struct Bucket {
		Key key{};
		Value* ptrValue{ nullptr };
		bool is_occupied{ false };
		uint32_t hop_info{ 0 };
	};

	size_t wraparound(size_t index)
	{
		return index & (table_size - 1); // wraps around end of table
	}

	size_t distance(Iterator home_bucket, Iterator free_bucket)
	{
		return wraparound(free_bucket - home_bucket + table_size);
	}

	void place_in_bucket(Iterator free_bucket, Iterator home_bucket, Key key, Value* ptrValue)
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

	void print_table()
	{
		dump << "Complete table" << std::endl;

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

public:
	MyHash() : hash_table(table_size), dump(std::string(DUMP_PATH) + "_" + std::to_string(rand()), std::ios::trunc) {}

	MyHash(const MyHash&) = default;
	MyHash(MyHash&&) noexcept = default;
	MyHash& operator=(const MyHash&) = default;
	MyHash& operator=(MyHash&&) noexcept = default;

	~MyHash() {
		if (DEBUG)
			print_table();
	}

	// emplace: insert a value and keep pointer stable in value_pool
	void* emplace(const Key& key, const Value& value) {
		// Add to value pool
		value_pool.push_back(value);
		Value* ptrValue = &value_pool.back();

		// Insert to free home bucket
		Iterator home_bucket = index_to_itr(wraparound(hasher(key)));
		if (!home_bucket->is_occupied) {
			place_in_bucket(home_bucket, home_bucket, key, ptrValue);
			return nullptr;
		}

		// Minimal insertion: linear probe to find a free slot and place there
		// (full hopscotch algorithm not implemented yet)
		size_t idx = itr_to_index(home_bucket);
		for (size_t i = 1; i < table_size; ++i) {
			Iterator cand = index_to_itr(wraparound(idx + i));
			if (!cand->is_occupied) {
				place_in_bucket(cand, home_bucket, key, ptrValue);
				return nullptr;
			}
		}

		// table full (very unlikely for small tests) -- no-op
		return nullptr;
	}

	// find returns pointer to stored key and pointer to mapped value (or nulls)
	std::pair<const K*, V*> find(const K& key) {

		Iterator home_bucket = index_to_itr(wraparound(hasher(key)));
		if (home_bucket->is_occupied && home_bucket->key == key)
			return std::pair<const K*, V*>(&home_bucket->key, home_bucket->ptrValue);

		// Search neighborhood using hop_info bitmap (simple approach)
		uint32_t hop = home_bucket->hop_info;
		for (uint32_t bit = 0; bit < 32; ++bit) {
			if (hop & (1u << bit)) {
				size_t cand_idx = wraparound(itr_to_index(home_bucket) + bit);
				Iterator candidate = index_to_itr(cand_idx);
				if (candidate->is_occupied && candidate->key == key) {
					return std::pair<const K*, V*>(&candidate->key, candidate->ptrValue);
				}
			}
		}
		return std::pair<const K*, V*>(nullptr, nullptr);
	}

	std::pair<const K*, V*> end() {
		return std::pair<const K*, V*>(nullptr, nullptr);
	}
};