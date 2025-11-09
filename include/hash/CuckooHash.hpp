#pragma once
#include <table.h>
#include <unordered_map>
#include <utility>

#define START_SIZE 100
#define LOAD_FACTOR 0.8
#define MAX_ITTER 10

template <typename K, typename V> struct Node {
    K key;
    V value;
};

template <typename K> class hasher {
private: 
    size_t divver;
    size_t modder;
    std::hash<K> hash;
public: 
    hasher() {

    }

    hasher(size_t divver, size_t modder) {
        this->divver = divver;
        this->modder = modder;
    }

    void change_divver(size_t divver) {
        this->divver = divver;
    }

    void change_divver(int offset) {
        this->divver += offset;
    }

    void change_modder(size_t modder) {
        this->modder = modder;
    }

    void change_modder(int offset) {
        this->modder += offset;
    }

    size_t compute(K key) {
        return (this->hash(key) / this->divver) % this->modder;
    }
};

template <typename K, typename V> class MyHash {
private:
    size_t size;
    size_t filled;
    double lf;
    hasher<K> h[2];
    Node<K,V> **table[2];



    void double_table() {
        this->size *= 2;
        this->table[0] = (Node<K,V>**)malloc(this->size * sizeof(Node<K,V>*));
        this->table[1] = (Node<K,V>**)malloc(this->size * sizeof(Node<K,V>*));
        for (size_t i = 0; i < this->size; i++) {
            table[0][i] = nullptr;
            table[1][i] = nullptr;
        }
        this->filled = 0;
    }

    void update_hashers() {
        this->h[0].change_divver((size_t)1);
        this->h[0].change_modder(this->size);
        this->h[1].change_divver(this->size);
        this->h[1].change_modder(this->size);
    }

    void discard_tables() {
        free(this->table[0]);
        free(this->table[1]);
    }

    void rehash_table() {
        Node<K,V> **oldTable[2];
        oldTable[0] = this->table[0];
        oldTable[1] = this->table[1];
        size_t oldSize = this->size;

        bool done = false;
        int errCount;

        // repeatedly rehash the table, keeping the original (oldTable) intact
        while (!done) {
            // increase table size
            this->double_table();        

            // change hash functions
            this->update_hashers();

            // insert everything from original table
            for (size_t i = 0; i < oldSize; i++) {
                errCount = 0;
                for (size_t sel = 0; sel < 2; sel++) {
                    if (oldTable[sel][i] == nullptr) {
                        continue;
                    }
                    errCount += (insert_without_rehash(oldTable[sel][i]) == nullptr ? 0 : 1);
                }
                if (errCount != 0) {
                    this->discard_tables(); // free failed new tables
                    break;
                }
            }

            if (errCount == 0) {
                // this point should be reachable only by a correct rehash 
                done = true; // breake the rehashing loop on the first complete rehash
            }
        }

        free(oldTable[0]);
        free(oldTable[1]);
    }

    // helper function to insert
    // insert a node without rehashing when needed. If the insert fails, return the node that
    // was not inserted
    Node<K,V> * insert_without_rehash(Node<K,V> * node) {
        size_t pos = this->h[0].compute(node->key);
        Node<K,V> * currNode = node;
        int selected = 0;

        for (int i = 0; i < MAX_ITTER; i++) {
            // insert to empty and be done
            if (this->table[selected][pos] == nullptr) {
                this->table[selected][pos] = currNode;
                this->filled++;
                return nullptr;
            }
            
            Node<K,V> * temp = this->table[selected][pos];
            this->table[selected][pos] = currNode;
            currNode = temp;

            selected = (selected + 1) % 2;
            pos = this->h[selected].compute(currNode->key);
        }

        return currNode; // if failed, return the non-inserted node
    }


    int insert_node(Node<K,V> * node) {
        Node<K,V> * currNode = node;
        if ((currNode = insert_without_rehash(node)) != nullptr) {
            rehash_table();
            insert_node(currNode); // remember to insert the failed node
        }
        return 0;
    }

public:

    MyHash() {
        this->size = START_SIZE;
        this->lf = LOAD_FACTOR;
        this->table[0] = (Node<K,V>**)malloc(this->size * sizeof(Node<K,V>*));
        this->table[1] = (Node<K,V>**)malloc(this->size * sizeof(Node<K,V>*));
        for (size_t i = 0; i < this->size; i++) {
            table[0][i] = nullptr;
            table[1][i] = nullptr;
        }
        this->filled = 0;

        this->h[0].change_divver((size_t)1);
        this->h[0].change_modder(this->size);
        this->h[1].change_divver(this->size);
        this->h[1].change_modder(this->size);
    };
    
    std::pair<K*, V*> find(K key) {
        // check on table 1
        size_t pos1 = this->h[0].compute(key);
        if (table[0][pos1] == nullptr) {
            return std::pair<K*, V*> (nullptr, nullptr); 
        }
        if (table[0][pos1]->key == key) {
            return std::pair<K*,V*> (&(table[0][pos1]->key), &(table[0][pos1]->value));
        }
        // check on table 2
        size_t pos2 = this->h[1].compute(key);
        if (table[1][pos2] == nullptr) {
            return std::pair<K*, V*> (nullptr, nullptr);
        }
        if (table[1][pos2]->key == key) {
            return std::pair<K*,V*> (&(table[1][pos2]->key), &(table[1][pos2]->value));
        }
        // not found
        return std::pair<K*, V*> (nullptr, nullptr);
    }

    std::pair<K*, V*> end() {
        return std::pair<K*, V*> (nullptr, nullptr);
    }

    void* emplace(K key, V value) { 

        if ((this->filled + 1)*2 / (double)(this->size) > this->lf) {
            rehash_table();
        }

        Node<K,V> *currNode = new Node<K,V>{key, value};

        this->insert_node(currNode);

        return nullptr;
    }

    ~MyHash() {
        for (size_t i = 0; i < this->size; i++) {
            if (table[0][i] != nullptr) {
                delete table[0][i];
            }
            if (table[1][i] != nullptr) {
                delete table[1][i];
            }
        }
        free(table[0]);
        free(table[1]);
    };
};