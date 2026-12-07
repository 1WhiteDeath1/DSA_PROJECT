#pragma once
#include <iostream>
#include <string>
using namespace std;
using ID = unsigned long long;
using Word = unsigned int;
static_assert(sizeof(Word) == 4, "PaperTrail needs a 32-bit unsigned hash word.");
static_assert(sizeof(ID) == 8, "PaperTrail needs a 64-bit ID.");

inline string num(ID n) {
    return to_string(n);
}

inline void require(bool ok, const string &reason) {
    if (!ok) {
        throw reason;
    }
}

inline void invariant(bool ok, const char *name, const string &detail) {
    if (!ok) {
        throw string("INVARIANT FAILED: ") + name + ": " + detail;
    }
}

void noteMade();
void noteFreed();
void *trackedAcquire(size_t bytes);
void trackedRelease(void *p);

struct Tracked {
    static void *operator new(size_t bytes) {
        return trackedAcquire(bytes);
    }

    static void operator delete(void *p) {
        trackedRelease(p);
    }
};

template <class T> T *newArray(int n) {
    T *items = new T[n]();
    noteMade();
    return items;
}

template <class T> void deleteArray(T *items) {
    if (items) {
        delete[] items;
        noteFreed();
    }
}

template <class T> void swapValues(T &a, T &b) {
    T temp = a;
    a = b;
    b = temp;
}

template <class T> class Array {
    T *data = nullptr;
    int capacity = 0;
    int used = 0;

public:
    Array() = default;

    Array(const Array &other) {
        for (int i = 0; i < other.size(); ++i) {
            push(other[i]);
        }
    }

    Array &operator=(Array other) {
        swap(other);
        return *this;
    }

    ~Array() {
        deleteArray(data);
    }

    void swap(Array &other) {
        swapValues(data, other.data);
        swapValues(capacity, other.capacity);
        swapValues(used, other.used);
    }

    int size() const {
        return used;
    }

    T &operator[](int i) {
        return data[i];
    }

    const T &operator[](int i) const {
        return data[i];
    }

    void push(T value) {
        if (used == capacity) {
            int next = capacity ? capacity * 2 : 4;
            T *fresh = newArray<T>(next);
            for (int i = 0; i < used; ++i) {
                fresh[i] = data[i];
            }
            deleteArray(data);
            data = fresh;
            capacity = next;
        }
        data[used++] = value;
    }

    T pop() {
        T value = data[--used];
        data[used] = T();
        return value;
    }

    void erase(int i) {
        for (int j = i + 1; j < used; ++j) {
            data[j - 1] = data[j];
        }
        pop();
    }

    void insert(int i, T value) {
        push(value);
        for (int j = used - 1; j > i; --j) {
            data[j] = data[j - 1];
        }
        data[i] = value;
    }
};

template <class T> class Stack {
    Array<T> items;

public:
    int size() const {
        return items.size();
    }

    void push(T item) {
        items.push(item);
    }

    T pop() {
        return items.pop();
    }
};

template <class T> class Ring {
    T *slots = nullptr;
    int cap = 0, front = 0, count = 0;

public:
    Ring() = default;
    Ring(const Ring &) = delete;
    Ring &operator=(const Ring &) = delete;

    ~Ring() {
        deleteArray(slots);
    }

    int size() const {
        return count;
    }

    const T &get(int i) const {
        return slots[(front + i) % cap];
    }

    void swap(Ring &other) {
        swapValues(slots, other.slots);
        swapValues(cap, other.cap);
        swapValues(front, other.front);
        swapValues(count, other.count);
    }

    void push(const T &value) {
        if (count == cap) {
            int next = cap ? cap * 2 : 4;
            T *fresh = newArray<T>(next);
            for (int i = 0; i < count; ++i) {
                fresh[i] = get(i);
            }
            deleteArray(slots);
            slots = fresh;
            cap = next;
            front = 0;
        }
        slots[(front + count) % cap] = value;
        ++count;
    }

    T pop() {
        T value = slots[front];
        slots[front] = T();
        front = (front + 1) % cap;
        --count;
        return value;
    }
};

inline Word hashKey(ID id) {
    return static_cast<Word>(id) * 2654435761u;
}

inline Word hashKey(const string &key) {
    Word h = 2166136261u;
    for (unsigned char byte : key) {
        h ^= byte;
        h *= 16777619u;
    }
    return h;
}

inline Word secondHash(const string &key) {
    Word h = 5381u;
    for (unsigned char byte : key) {
        h = h * 33u + byte;
    }
    return h | 1u;
}

template <class K, class V> struct MapEntry : Tracked {
    K key;
    V value;
    MapEntry *next;
};

template <class K, class V> struct MapItem {
    K key;
    V value;
};

template <class K, class V> class Map {
    MapEntry<K, V> **buckets = nullptr;
    int cap = 0, used = 0;

    void append(MapEntry<K, V> *e) {
        MapEntry<K, V> **link = &buckets[hashKey(e->key) % cap];
        while (*link) {
            link = &(*link)->next;
        }
        *link = e;
        e->next = nullptr;
    }

    void grow() {
        MapEntry<K, V> **old = buckets;
        int oldCap = cap;
        cap = cap ? cap * 2 : 8;
        buckets = newArray<MapEntry<K, V> *>(cap);
        for (int i = 0; i < oldCap; ++i) {
            MapEntry<K, V> *p = old[i];
            while (p) {
                MapEntry<K, V> *next = p->next;
                append(p);
                p = next;
            }
        }
        deleteArray(old);
    }

public:
    Map() = default;
    Map(const Map &) = delete;
    Map &operator=(const Map &) = delete;

    ~Map() {
        for (int i = 0; i < cap; ++i) {
            MapEntry<K, V> *p = buckets[i];
            while (p) {
                MapEntry<K, V> *next = p->next;
                delete p;
                p = next;
            }
        }
        deleteArray(buckets);
    }

    int size() const {
        return used;
    }

    V *find(const K &key) const {
        if (!cap) {
            return nullptr;
        }
        MapEntry<K, V> *p = buckets[hashKey(key) % cap];
        while (p && p->key != key) {
            p = p->next;
        }
        return p ? &p->value : nullptr;
    }

    void put(const K &key, const V &value) {
        if (V *old = find(key)) {
            *old = value;
            return;
        }
        if (!cap) {
            grow();
        }
        MapEntry<K, V> *entry = new MapEntry<K, V>;
        entry->key = key;
        entry->value = value;
        entry->next = nullptr;
        append(entry);
        if (++used > cap - cap / 4) {
            grow();
        }
    }

    void erase(const K &key) {
        if (!cap) {
            return;
        }
        MapEntry<K, V> **link = &buckets[hashKey(key) % cap];
        while (*link && (*link)->key != key) {
            link = &(*link)->next;
        }
        if (*link) {
            MapEntry<K, V> *old = *link;
            *link = old->next;
            delete old;
            --used;
        }
    }

    Array<MapItem<K, V>> items() const {
        Array<MapItem<K, V>> result;
        for (int i = 0; i < cap; ++i) {
            for (MapEntry<K, V> *p = buckets[i]; p; p = p->next) {
                result.push({p->key, p->value});
            }
        }
        return result;
    }
};

template <class T, class Less> void stableSort(Array<T> &a, Less less) {
    if (a.size() < 2) {
        return;
    }
    Array<T> buffer = a;
    for (int width = 1; width < a.size(); width *= 2) {
        for (int base = 0; base < a.size(); base += 2 * width) {
            int mid = base + width < a.size() ? base + width : a.size();
            int end = mid + width < a.size() ? mid + width : a.size();
            int left = base, right = mid;
            for (int out = base; out < end; ++out) {
                if (right < end && (left == mid || less(a[right], a[left]))) {
                    buffer[out] = a[right++];
                } else {
                    buffer[out] = a[left++];
                }
            }
        }
        a.swap(buffer);
    }
}

inline bool alnumASCII(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

inline string lower(string s) {
    for (char &c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

inline bool word(const string &s) {
    if (s.empty()) {
        return false;
    }
    for (char c : s) {
        if (!alnumASCII(c)) {
            return false;
        }
    }
    return true;
}

inline string::size_type characters(const string &value) {
    string::size_type total = 0;
    for (unsigned char byte : value) {
        if ((byte & 0xc0u) != 0x80u) {
            ++total;
        }
    }
    return total;
}

inline bool validName(const string &s) {
    if (s.empty() || s.size() > 32) {
        return false;
    }
    for (char c : s) {
        if (!alnumASCII(c) && c != '.' && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

inline Array<string> tokens(const string &s) {
    Array<string> words;
    string token;
    for (char c : s) {
        if (alnumASCII(c)) {
            token += c;
        } else if (!token.empty()) {
            words.push(lower(token));
            token.clear();
        }
    }
    if (!token.empty()) {
        words.push(lower(token));
    }
    return words;
}

inline string ext(const string &name) {
    string::size_type dot = name.rfind('.');
    return dot == string::npos ? "" : name.substr(dot);
}

inline ID number(const string &s) {
    ID value = 0;
    require(!s.empty(), "expected a non-negative integer");
    for (char c : s) {
        require(c >= '0' && c <= '9', "expected a non-negative integer");
        unsigned digit = static_cast<unsigned>(c - '0');
        require(value <= (~ID(0) - digit) / 10, "number is too large");
        value = value * 10 + digit;
    }
    return value;
}

inline int small(const string &s) {
    ID n = number(s);
    require(n <= 2147483647, "number is too large");
    return static_cast<int>(n);
}

inline string plural(ID n, const string &singular, const string &many) {
    return num(n) + " " + (n == 1 ? singular : many);
}
