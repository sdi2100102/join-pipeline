#pragma once
#include <table.h>
#include <unordered_map>
#include <utility>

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
    std::hash<K> hasher;
    map_t hash_table;
    
    std::unordered_map<K, V> table; // TODO: remove

    struct Bucket {
        Key key{};
        Value* ptrValue{ nullptr };
        bool is_occupied{ false };
        uint32_t hop_info{ 0 };
    };

    size_t hash_to_index(size_t hash_value)
    {
        return hash_value & table_size - 1;
    }

    void place_in_bucket(Bucket& target_bucket, Bucket& home_bucket, Key key, Value* ptrValue)
    {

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

        Bucket& home_bucket = hash_table.at(hash_to_index(hasher(key)));
            if(!home_bucket.is_occupied)
                place_in_bucket(home_bucket,home_bucket,key,ptrValue);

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
    }

    std::pair<const K*, V*> end() {
        return std::pair<const K*, V*>(nullptr, nullptr);
    }
};