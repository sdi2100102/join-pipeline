#pragma once
#include <table.h>
#include <unordered_map>
#include <utility>

/* Wrapper for STL unordered map */
template <typename K, typename V>
class MyHash {
public:
    using map_t = std::unordered_map<K, V>;
    using iterator = typename map_t::iterator;
    using const_iterator = typename map_t::const_iterator;
    using key_type = K;
    using mapped_type = V;

    MyHash() = default;
    MyHash(const MyHash&) = default;
    MyHash(MyHash&&) noexcept = default;
    MyHash& operator=(const MyHash&) = default;
    MyHash& operator=(MyHash&&) noexcept = default;
    ~MyHash() = default;

    // iterator find(const K& key) { return table.find(key); }
    // const_iterator find(const K& key) const { return table.find(key); }
    std::pair<const K*, V*> find(const K& key) {
        if (table.find(key) == table.end()) {
            return std::pair<K*, V*> (nullptr, nullptr);
        }
        // return std::pair<K*, V*> (&(table.find(key)->first), &(table.find(key)->second));
        auto itr = table.find(key);
        K f = itr->first;
        const K* fp = &(itr->first);
        V s = itr->second;
        V* sp = &(itr->second);
        // return std::pair<K*, V*> (itr->first, itr->second);
        // return std::pair<const K*, V*> (nullptr, nullptr);
        return std::pair<const K*, V*> (fp, sp);
    }

    // iterator end() { return table.end(); }
    // const_iterator end() const { return table.end(); }
    std::pair<const K*, V*> end() {
        return std::pair<const K*, V*> (nullptr, nullptr);
    }

    // emplace by constructing the mapped value in-place
    template <typename... Args>
    std::pair<iterator, bool> emplace(const K& key, Args&&... args) {
        auto p = table.emplace(std::piecewise_construct,
                               std::forward_as_tuple(key),
                               std::forward_as_tuple(std::forward<Args>(args)...));
        return {p.first, p.second};
    }

    // convenience overload for inserting an existing mapped value
    std::pair<iterator, bool> emplace(const K& key, const V& value) {
        auto p = table.emplace(key, value);
        return {p.first, p.second};
    }

private:
    map_t table;
};