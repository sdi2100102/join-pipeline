#pragma once
#include <table.h>
#include <utility>
#include <iostream>

#define START_SIZE 10000000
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
            // this->emplace(oldTable[pos]->key, oldTable[pos]->value);
            // delete oldTable[pos];
            insert_node(oldTable[pos]);
        }
               
        free(oldTable);
    }

    int insert_node(Node<K,V> * node) {
        size_t h = this->hash_function(node->key);
        Node<K,V> *currNode = node;

        int pos = h;
        while (true) {
            if (this->table[pos] == nullptr) { // if simple insert is possible, instert and stop 
                this->table[pos] = currNode;
                this->filled++;
                return 0;
                break;
            }
            // if (table[pos]->key == currNode->key) { // possible duplicate key handler
            //     table[pos]->value = currNode->value;
            //     return &(currNode->value);
            //     break;
            // }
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

            continue;
        }

        return 1;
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
        
        // i need to calculate the position AFTER a possible rehash
        if ((double)(this->filled + 1)/(double)(this->size) > LOAD_FACTOR) {
            this->rehash_table();
        }

        Node<K,V> *currNode = new Node<K,V>{key, value, 0};

        this->insert_node(currNode);

        return nullptr;
    }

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