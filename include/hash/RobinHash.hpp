#pragma once
#include <table.h>
#include <utility>

#define START_SIZE 1000000
#define LOAD_FACTOR 0.8

template <typename K, typename V> struct Node {
    K key;
    V value;
    int depth;
};

template <typename K, typename V> class MyHash {
private:
    size_t size;
    size_t filled;
    std::hash<K> hasher;
    Node<K,V> **table;

    size_t hash_function(K key) {
        return this->hasher(key) % this->size;
    }

    void rehash_table() {
        Node<K,V> ** oldTable = this->table;
        this->size *= 2;
        this->table = (Node<K,V>**)malloc(this->size * sizeof(Node<K,V>*));
        for (size_t i = 0; i < this->size; i++) {
            this->table[i] = nullptr;
        }
        this->filled = 0;

        for (size_t pos = 0; pos < this->size/2; pos++) {
            if (oldTable[pos] == nullptr) { continue; }
            this->emplace(oldTable[pos]->key, oldTable[pos]->value);
            delete oldTable[pos];
        }
               
        free(oldTable);
    }

public:

    // constructor
    MyHash() {
        this->size = START_SIZE;
        this->table = (Node<K,V>**)malloc(this->size * sizeof(Node<K,V>*));
        for (size_t i = 0; i < this->size; i++) {
            table[i] = nullptr;
        }
        this->filled = 0;
    };

    // find function: returns the found pair of key, value OR null, null if not found
    std::pair<K*, V*> find(K key) {
        size_t h = this->hash_function(key);
        size_t depth = 0;
        int pos = h;
        do {
            if (table[pos] == nullptr) {
                break;
            }
            if (table[pos]->key == key) {
                return std::pair<K*,V*> (&(table[pos]->key), &(table[pos]->value));
            }
            depth++;
            pos++;
            if (pos == this->size) {
                pos = 0;
            }
        } while (pos != h); // pos == h here only if a full loop has occured

        return std::pair<K*, V*> (nullptr, nullptr);
    }

    // dummy end to comply with pre-existing api
    std::pair<K*, V*> end() {
        return std::pair<K*, V*> (nullptr, nullptr);
    }

    // insert function
    void* emplace(K key, V value) {
        size_t h = this->hash_function(key);
        Node<K,V> *currNode = new Node<K,V>{key, value, 0};

        if ((double)(this->filled + 1)/(double)(this->size) > LOAD_FACTOR) {
            // std::cout << "must rehash" << std::endl;
            this->rehash_table();
        }

        int pos = h;
        while (true) { // exit condition will be inside the loop

            if (table[pos] == nullptr) { // if simple insert is possible, instert and stop 
                table[pos] = currNode;
                this->filled++;
                break;
            }
            if (table[pos]->depth < currNode->depth) { // if swap, continue with swapped item
                Node<K,V> *temp = table[pos];
                table[pos] = currNode;
                currNode = temp;
            }
            pos++; // if none of the above, simply continue searching
            currNode->depth++;
            if (pos >= size) { // loop to start if needed
                pos = 0;
            }

            // TODO: check this condition
            // // debug:
            // if (pos == h) {
            //     std::cout << "something went wrong: looped around the hash table" << std::endl;
            //     exit;
            // }

            continue;
        }

        // std::cout << "insertion failed" << std::endl;

        return nullptr;
    }

    // // debug
    // void debug_printer() {
    //     std::cout << "Size: " << this->size << " | Load: " << this->filled << "/" << this->size << std::endl;

    //     for (int pos = 0; pos < this->size; pos++) {
    //         std::cout << "Pos: " << pos;
    //         if (this->table[pos] == nullptr) {
    //             std::cout << " Null" << std::endl;
    //         }
    //         else {
    //             std::cout << " Key: " << this->table[pos]->key << " Val: " << this->table[pos]->value << " depth: " << this->table[pos]->depth << std::endl;
    //         }
    //     }
    // }

    // destructor
    ~MyHash() {
        for (size_t i = 0; i < this->size; i++) {
            if (table[i] != nullptr) {
                delete table[i];
            }
        }
        free(table);
    };
};