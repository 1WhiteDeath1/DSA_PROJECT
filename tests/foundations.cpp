#include "../model.hpp"

namespace {
int cases = 0;

void expect(bool passed, const string &which) {
    ++cases;
    if (!passed) {
        throw "failed: " + which;
    }
}

struct Item {
    int priority, order;
};

struct HigherPriority {
    bool operator()(Item x, Item y) const {
        return x.priority > y.priority;
    }
};

struct Less {
    bool operator()(int x, int y) const {
        return x < y;
    }
};

void containers() {
    Array<int> a;
    for (int i = 0; i < 257; ++i) {
        a.push(i);
    }
    Array<int> copy = a;
    copy.erase(100);
    copy.insert(100, 999);
    expect(a[100] == 100 && copy[100] == 999 && copy.size() == 257,
           "array owns independent storage");
    Stack<int> stack;
    Ring<int> queue;
    for (int i = 0; i < 4; ++i) {
        queue.push(i);
        stack.push(i);
    }
    expect(queue.pop() == 0 && queue.pop() == 1, "FIFO front");
    for (int i = 4; i <= 8; ++i) {
        queue.push(i);
    }
    for (int i = 0; i < 7; ++i) {
        expect(queue.get(i) == i + 2, "ring preserves logical order");
    }
    for (int i = 3; i >= 0; --i) {
        expect(stack.pop() == i, "stack is LIFO");
    }
    while (queue.size()) {
        queue.pop();
    }
    queue.push(25);
    expect(queue.pop() == 25, "empty ring can be reused");
    Map<ID, int> map;
    for (int i = 0; i < 200; ++i) {
        map.put(ID(i) * 16, i);
    }
    for (int i = 0; i < 200; ++i) {
        expect(map.find(ID(i) * 16) && *map.find(ID(i) * 16) == i,
               "rehash retains collision chains");
    }
    map.put(16, 71);
    map.erase(32);
    expect(map.size() == 199 && *map.find(16) == 71 && !map.find(32), "overwrite and unlink");

    Array<Item> items;
    for (int i = 0; i < 20; ++i) {
        items.push({i % 2, i});
    }
    stableSort(items, HigherPriority());
    for (int i = 0; i < 20; ++i) {
        expect(items[i].order == (i < 10 ? 2 * i + 1 : 2 * (i - 10)), "stable descending order");
    }

    BoundedHeap<int, Less> heap(3);
    int scores[] = {10, 71, 5, 40, 92};
    for (int score : scores) {
        heap.offer(score);
    }
    expect(heap.pop() == 40 && heap.pop() == 71 && heap.pop() == 92, "bounded top three");
}

void trees() {
    Text tree;
    Array<ID> oracle;
    Word state = 73;
    for (ID id = 1; id <= 450; ++id) {
        state = state * 1664525u + 1013904223u;
        int at = static_cast<int>(state % static_cast<Word>(oracle.size() + 1));
        oracle.insert(at, id);
        tree.insert(at + 1, id, num(id), "a");
        tree.check("insertion");
    }
    while (oracle.size()) {
        state = state * 1664525u + 1013904223u;
        int at = static_cast<int>(state % static_cast<Word>(oracle.size()));
        Line *l = tree.select(at + 1);
        expect(l->id == oracle[at] && Text::rank(l) == at + 1 && tree.find(l->id) == l,
               "rank/select against plain array");
        Op op;
        op.id = l->id;
        op.kind = DeleteLine;
        tree.apply(op);
        expect(!tree.find(op.id), "erased ID removed");
        tree.check("deletion");
        oracle.erase(at);
    }
    Index index;
    for (int i = 0; i < 200; ++i) {
        string key = "w" + num((i * 73) % 200);
        index.update(key, {2, 5}, true);
        index.update(key, {1, 6}, true);
        index.update(key, {2, 5}, true);
        index.check();
    }
    int keys = 0;
    Array<IndexHit> hits = index.scan("w1", true);
    for (int h = 0; h < hits.size(); ++h) {
        const Array<Posting> &p = *hits[h].list;
        ++keys;
        expect(p.size() == 2 && p[0].file == 1 && p[1].file == 2, "sorted unique postings");
    }
    expect(keys == 111, "linked-leaf prefix range");
    index.purge(1);
    for (int i = 0; i < 200; ++i) {
        index.update("w" + num((i * 37) % 200), {2, 5}, false);
        index.check();
    }
    keys = 0;
    keys = index.scan("", true).size();
    expect(keys == 0, "empty B+ root");
}

void probabilistic() {
    expect(hashKey("hello") == 0x4f9f2cabu && hashKey(ID(9)) == 2415085369u,
           "specified 32-bit hashes");
    Filter plain(7, 3);
    plain.probe("eggs", 1);
    Filter child = plain;
    expect(child.probe("eggs"), "copied head filter");
    Filter counts(1, 1, true);
    for (int i = 0; i < 20; ++i) {
        counts.probe(num(i), 1);
    }
    for (int i = 0; i < 20; ++i) {
        counts.probe(num(i), -1);
    }
    expect(counts.saturated() == 1 && counts.probe("other"), "sticky saturation survives removals");
    expect(percent2(power(occupied(0.7), 7)) == "0.82%", "false-positive formula");
}
}

int main() {
    try {
        containers();
        trees();
        probabilistic();
        cout << cases << " assertions passed\n";
        return 0;
    } catch (const string &error) {
        cout << error << "\n";
        return 1;
    }
}
