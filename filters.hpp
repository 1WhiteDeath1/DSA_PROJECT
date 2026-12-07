#pragma once
#include "core.hpp"

class Filter : public Tracked {
    Array<unsigned char> data;
    int m, k;
    bool counting;

public:
    Filter(int positions = 32768, int hashes = 3, bool counts = false)
        : m(positions), k(hashes), counting(counts) {
        int bytes = counts ? m : (m / 8 + (m % 8 != 0));
        for (int i = 0; i < bytes; ++i) {
            data.push(0);
        }
    }

    bool probe(const string &key, int change = 0) {
        ID h1 = hashKey(key), h2 = secondHash(key);
        for (int i = 0; i < k; ++i) {
            int p = static_cast<int>((h1 + static_cast<ID>(i) * h2) % static_cast<ID>(m));
            if (counting) {
                unsigned char &counter = data[p];
                if (change > 0 && counter < 15) {
                    ++counter;
                }
                if (change < 0 && counter && counter < 15) {
                    --counter;
                }
                if (!change && !counter) {
                    return false;
                }
            } else {
                unsigned char mask = static_cast<unsigned char>(1u << (p % 8));
                if (change > 0) {
                    data[p / 8] |= mask;
                } else if (!(data[p / 8] & mask)) {
                    return false;
                }
            }
        }
        return true;
    }

    int saturated() const {
        int total = 0;
        for (int i = 0; i < data.size(); ++i) {
            if (data[i] == 15) {
                ++total;
            }
        }
        return total;
    }

    void check() const {
        if (counting) {
            for (int i = 0; i < data.size(); ++i) {
                invariant(data[i] <= 15, "block-counter", num(i));
            }
        }
    }
};

struct Alphabetical {
    bool operator()(const string &a, const string &b) const {
        return a < b;
    }
};

class Blocklist {
    Map<string, bool> exact;
    Filter filter{1024, 3, true};
    ID avoided = 0;

public:
    void change(string s, bool add, ostream &out) {
        require(word(s), "a blocked word may contain only letters and digits");
        s = lower(s);
        bool present = exact.find(s) != nullptr;
        require(add ? !present : present, s + (add ? " is already blocked" : " is not blocked"));
        if (add) {
            exact.put(s, true);
        } else {
            exact.erase(s);
        }
        filter.probe(s, add ? 1 : -1);
        out << (add ? "blocked " : "unblocked ") << s << "\n";
    }

    bool has(const string &key) const {
        return exact.find(key) != nullptr;
    }

    bool scan(const string &text, int line, ostream *warnings, bool record) {
        bool hit = false;
        Array<string> words = tokens(text);
        for (int i = 0; i < words.size(); ++i) {
            const string &key = words[i];
            if (!filter.probe(key)) {
                if (record) {
                    ++avoided;
                }
                continue;
            }
            if (!has(key)) {
                continue;
            }
            hit = true;
            if (warnings) {
                *warnings << "warning: line " << line << " contains blocked word \"" << key
                          << "\"\n";
            }
        }
        return hit;
    }

    void print(ostream &out) const {
        Array<string> words;
        Array<MapItem<string, bool>> entries = exact.items();
        for (int i = 0; i < entries.size(); ++i) {
            words.push(entries[i].key);
        }
        stableSort(words, Alphabetical());
        for (int i = 0; i < words.size(); ++i) {
            out << words[i] << "\n";
        }
        out << "exact lookups avoided: " << avoided << "\n";
    }

    void check() {
        filter.check();
        Array<MapItem<string, bool>> entries = exact.items();
        for (int i = 0; i < entries.size(); ++i) {
            invariant(entries[i].value && filter.probe(entries[i].key), "block-filter",
                      entries[i].key);
        }
    }
};

inline double occupied(double x) {
    int halves = 0;
    while (x > 0.5) {
        x *= 0.5;
        ++halves;
    }
    double term = x, sum = x;
    for (int i = 2; i <= 23; ++i) {
        term *= -x / i;
        sum += term;
    }
    while (halves--) {
        sum = sum * (2.0 - sum);
    }
    return sum;
}

inline double power(double base, int exponent) {
    double result = 1;
    while (exponent) {
        if (exponent % 2) {
            result *= base;
        }
        base *= base;
        exponent /= 2;
    }
    return result;
}

inline string percent2(double probability) {
    int units = static_cast<int>(probability * 10000.0 + 0.5);
    return num(units / 100) + "." + (units % 100 < 10 ? "0" : "") + num(units % 100) + "%";
}

inline void experiment(bool counting, int m, int k, int n, ostream &out) {
    require(m > 0 && k > 0, "filter size and hash count must be positive");
    Filter filter(m, k, counting);
    for (int i = 0; i < n; ++i) {
        filter.probe("w" + num(i), 1);
    }
    int hits = 0;
    for (int i = 0; i < 10000; ++i) {
        if (filter.probe("x" + num(i))) {
            ++hits;
        }
    }
    double formula = power(occupied(static_cast<double>(k) * n / m), k);
    out << "fptest " << (counting ? "counting" : "bloom") << " m=" << m << " k=" << k << " n=" << n
        << "\n";
    out << "formula : " << percent2(formula) << "    (1 - e^(-kn/m))^k\n";
    out << "measured : " << percent2(hits / 10000.0) << "    (" << hits
        << " of 10000 queries answered \"probably present\")\n";
    if (counting) {
        out << "saturated counters: " << filter.saturated() << "\n";
    }
}

template <class T, class Less> class BoundedHeap {
    Array<T> items;
    int limit;
    Less less;

    void down(int i) {
        while (i < items.size() / 2) {
            int child = 2 * i + 1;
            if (child + 1 < items.size() && less(items[child + 1], items[child])) {
                ++child;
            }
            if (!less(items[child], items[i])) {
                break;
            }
            swapValues(items[i], items[child]);
            i = child;
        }
    }

public:
    BoundedHeap(int n) : limit(n) {}

    int size() const {
        return items.size();
    }

    void offer(T value) {
        if (items.size() == limit) {
            if (less(items[0], value)) {
                items[0] = value;
                down(0);
            }
            return;
        }
        items.push(value);
        int i = items.size() - 1;
        while (i && less(items[i], items[(i - 1) / 2])) {
            swapValues(items[i], items[(i - 1) / 2]);
            i = (i - 1) / 2;
        }
    }

    T pop() {
        T result = items[0];
        T tail = items.pop();
        if (items.size()) {
            items[0] = tail;
            down(0);
        }
        return result;
    }
};
