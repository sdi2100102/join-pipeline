#pragma once
#include <table.h>
#include <unordered_map>
#include <utility>
#include <stdio.h>
#include <iostream>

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

    // static constexpr size_t table_size = 1ull << 22; // ~4 million // TODO: revert
    static constexpr size_t table_size = 1ull << 3;
    std::hash<K> hasher;
    map_t hash_table;

    std::unordered_map<K, V> table; // TODO: remove

    struct Bucket {
        Key key{};
        Value* ptrValue{ nullptr };
        bool is_occupied{ false };
        uint32_t hop_info{ 0 };
    };

    size_t wraparound(size_t index)
    {
        return index & table_size - 1; // wraps around end of table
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
    }

    Iterator index_to_itr(size_t index)
    {
        return hash_table.begin() + index;
    }

    size_t itr_to_index(Iterator itr)
    {
        return itr - hash_table.begin();
    }

public:
    MyHash() : hash_table(table_size) {}
    MyHash(const MyHash&) = default;
    MyHash(MyHash&&) noexcept = default;
    MyHash& operator=(const MyHash&) = default;
    MyHash& operator=(MyHash&&) noexcept = default;
    ~MyHash() = default;

    template <typename... Args>
    std::pair<TempIterator, bool> emplace(const K& key, Args&&... args) { // TODO: change args to Value*
        auto p = table.emplace(std::piecewise_construct,
            std::forward_as_tuple(key),
            std::forward_as_tuple(std::forward<Args>(args)...));
        Value* ptrValue = nullptr; // TODO: remove

        // Bucket& home_bucket; 
        Iterator home_bucket = index_to_itr(wraparound(hasher(key)));
        if (!home_bucket->is_occupied)
            place_in_bucket(home_bucket, home_bucket, key, ptrValue);

        return { p.first, p.second };
    }

    std::pair<const K*, V*> find(const K& key) {
        if (table.find(key) == table.end()) {
            return std::pair<K*, V*>(nullptr, nullptr);
        }
        auto itr = table.find(key);
        K f = itr->first;
        const K* fp = &(itr->first);
        V s = itr->second;
        V* sp = &(itr->second);
        return std::pair<const K*, V*>(fp, sp);

        // Iterator home_bucket=index_to_itr(wraparound(hasher(key)));
        // if(!home_bucket->is_occupied && home_bucket->key==key)
            // return std::pair<Key*, Value*>(home_bucket->key,home_bucket->ptrValue);
    }

    std::pair<const K*, V*> end() {
        return std::pair<const K*, V*>(nullptr, nullptr);
    }

    void print()
    {
        std::cout << "idx\tkey\tvalP\tocpd\tbitmap" << std::endl;
        for (Iterator itr = hash_table.begin(); itr <= hash_table.end(); itr++)
        {
            std::cout << itr_to_index(itr) << ":\t";
            std::cout << itr->key << "\t";
            std::cout << itr->ptrValue << "\t"; 
            std::cout << itr->is_occupied << "\t";
            std::cout << std::bitset<32>(itr->hop_info) << "\t";
            std::cout << std::endl;
        }
    }
};