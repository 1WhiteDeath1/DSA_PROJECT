#ifndef PAPERTRAIL_INDEX_HPP
#define PAPERTRAIL_INDEX_HPP
#include "core.hpp"

struct Posting {
    ID file = 0, line = 0;
};

inline bool before(Posting a, Posting b) {
    return a.file < b.file || (a.file == b.file && a.line < b.line);
}

inline int postingSlot(const Array<Posting> &list, Posting p) {
    int low = 0, high = list.size();
    while (low < high) {
        int mid = low + (high - low) / 2;
        if (before(list[mid], p)) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return low;
}

inline void post(Array<Posting> &list, Posting p, bool add) {
    int i = postingSlot(list, p);
    bool found = i < list.size() && !before(p, list[i]);
    if (add && !found) {
        list.insert(i, p);
    }
    if (!add && found) {
        list.erase(i);
    }
}

class Index {
    static const int order = 3;

    struct Node {
        bool leaf;
        int entryCount = 0;
        string keys[order];
        string low;
        Array<Posting> lists[order];
        Node *child[order + 1] = {};
        Node *next = nullptr;

        explicit Node(bool isLeaf) : leaf(isLeaf) {}
    };

    Node *root = new Node(true);

    static void fix(Node *node) {
        if (node->leaf) {
            node->low = node->entryCount ? node->keys[0] : "";
            return;
        }
        node->low = node->child[0]->low;
        for (int i = 1; i < node->entryCount; ++i) {
            node->keys[i - 1] = node->child[i]->low;
        }
    }

    static int branch(Node *node, const string &key) {
        int i = 0;
        while (i + 1 < node->entryCount && key >= node->keys[i]) {
            ++i;
        }
        return i;
    }

    static int lowerBound(Node *node, const string &key) {
        int i = 0;
        while (i < node->entryCount && node->keys[i] < key) {
            ++i;
        }
        return i;
    }

    static void moveSlot(Node *dst, int i, Node *src, int j) {
        if (src->leaf) {
            dst->keys[i] = src->keys[j];
            dst->lists[i].swap(src->lists[j]);
        } else {
            dst->child[i] = src->child[j];
        }
    }

    static void gap(Node *node, int i) {
        for (int j = node->entryCount; j > i; --j) {
            moveSlot(node, j, node, j - 1);
        }
        ++node->entryCount;
    }

    static void closeGap(Node *node, int i) {
        for (int j = i + 1; j < node->entryCount; ++j) {
            moveSlot(node, j - 1, node, j);
        }
        --node->entryCount;
        fix(node);
    }

    static Node *add(Node *node, const string &key, Posting p) {
        if (node->leaf) {
            int i = lowerBound(node, key);
            if (i == node->entryCount || node->keys[i] != key) {
                gap(node, i);
                node->keys[i] = key;
            }
            post(node->lists[i], p, true);
        } else {
            int i = branch(node, key);
            Node *sibling = add(node->child[i], key, p);
            if (sibling) {
                gap(node, i + 1);
                node->child[i + 1] = sibling;
            }
        }
        fix(node);
        int maximum = node->leaf ? order - 1 : order;
        if (node->entryCount <= maximum) {
            return nullptr;
        }
        Node *right = new Node(node->leaf);
        int cut = node->entryCount / 2;
        for (int i = cut; i < node->entryCount; ++i) {
            moveSlot(right, right->entryCount++, node, i);
        }
        node->entryCount = cut;
        if (node->leaf) {
            right->next = node->next;
            node->next = right;
        }
        fix(node);
        fix(right);
        return right;
    }

    static void repair(Node *parent, int i) {
        Node *node = parent->child[i];
        int minimum = node->leaf ? 1 : 2;
        if (node->entryCount >= minimum) {
            return;
        }
        Node *left = i ? parent->child[i - 1] : nullptr;
        Node *right = i + 1 < parent->entryCount ? parent->child[i + 1] : nullptr;
        if (left && left->entryCount > minimum) {
            gap(node, 0);
            moveSlot(node, 0, left, --left->entryCount);
            fix(left);
            fix(node);
        } else if (right && right->entryCount > minimum) {
            moveSlot(node, node->entryCount++, right, 0);
            closeGap(right, 0);
            fix(node);
        } else {
            Node *dst = left ? left : node;
            Node *src = left ? node : right;
            for (int j = 0; j < src->entryCount; ++j) {
                moveSlot(dst, dst->entryCount++, src, j);
            }
            if (dst->leaf) {
                dst->next = src->next;
            }
            fix(dst);
            closeGap(parent, left ? i : i + 1);
            delete src;
        }
    }

    static void remove(Node *node, const string &key, Posting p) {
        if (node->leaf) {
            int i = lowerBound(node, key);
            if (i < node->entryCount && node->keys[i] == key) {
                post(node->lists[i], p, false);
                if (!node->lists[i].size()) {
                    closeGap(node, i);
                }
            }
        } else {
            int i = branch(node, key);
            remove(node->child[i], key, p);
            repair(node, i);
        }
        fix(node);
    }

    static void destroy(Node *node) {
        if (!node->leaf) {
            for (int i = 0; i < node->entryCount; ++i) {
                destroy(node->child[i]);
            }
        }
        delete node;
    }

    static void verify(Node *node, bool top, int depth, int &leafDepth, Node *&last) {
        int minimum = top ? (node->leaf ? 0 : 2) : (node->leaf ? 1 : 2);
        invariant(node->entryCount >= minimum && node->entryCount <= (node->leaf ? order - 1 : order), "bplus-fill", node->low);
        if (node->leaf) {
            invariant(!last || (last->next == node && last->keys[last->entryCount - 1] < node->low),
                      "bplus-leaf-links", node->low);
            if (leafDepth < 0) {
                leafDepth = depth;
            }
            invariant(depth == leafDepth && (!node->entryCount || node->low == node->keys[0]), "bplus-leaf-depth",
                      node->low);
            for (int i = 0; i < node->entryCount; ++i) {
                invariant((!i || node->keys[i - 1] < node->keys[i]) && node->lists[i].size(), "bplus-key",
                          node->keys[i]);
                for (int j = 1; j < node->lists[i].size(); ++j) {
                    invariant(before(node->lists[i][j - 1], node->lists[i][j]), "posting-order",
                              node->keys[i]);
                }
            }
            last = node;
        } else {
            invariant(node->low == node->child[0]->low, "bplus-minimum", node->low);
            for (int i = 0; i < node->entryCount; ++i) {
                if (i) {
                    invariant(node->keys[i - 1] == node->child[i]->low, "bplus-separator", node->low);
                }
                verify(node->child[i], false, depth + 1, leafDepth, last);
            }
        }
    }

public:
    ~Index() {
        destroy(root);
    }

    void update(const string &key, Posting p, bool adding) {
        if (adding) {
            Node *right = add(root, key, p);
            if (right) {
                Node *fresh = new Node(false);
                fresh->entryCount = 2;
                fresh->child[0] = root;
                fresh->child[1] = right;
                fix(fresh);
                root = fresh;
            }
        } else {
            remove(root, key, p);
            if (!root->leaf && root->entryCount == 1) {
                Node *old = root;
                root = old->child[0];
                delete old;
            }
        }
    }

    template <class F> void scan(const string &term, bool prefix, F visit) const {
        Node *node = root;
        while (!node->leaf) {
            node = node->child[branch(node, term)];
        }
        int i = lowerBound(node, term);
        while (node) {
            for (; i < node->entryCount; ++i) {
                const string &key = node->keys[i];
                if (prefix ? key.compare(0, term.size(), term) != 0 : key != term) {
                    return;
                }
                visit(key, node->lists[i]);
                if (!prefix) {
                    return;
                }
            }
            node = node->next;
            i = 0;
        }
    }

    void purge(ID file) {
        Array<string> keys;
        Array<Posting> rows;
        scan("", true, [&](const string &key, const Array<Posting> &list) {
            for (int i = 0; i < list.size(); ++i) {
                if (list[i].file == file) {
                    keys.push(key);
                    rows.push(list[i]);
                }
            }
        });
        for (int i = 0; i < keys.size(); ++i) {
            update(keys[i], rows[i], false);
        }
    }

    void check() const {
        Node *last = nullptr;
        int d = -1;
        verify(root, true, 0, d, last);
        invariant(last && !last->next, "bplus-last-leaf", "unexpected successor");
    }
};
#endif
