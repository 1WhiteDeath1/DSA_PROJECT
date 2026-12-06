#ifndef PAPERTRAIL_TEXT_HPP
#define PAPERTRAIL_TEXT_HPP
#include "core.hpp"

struct Line {
    ID id;
    string text, author;
    Line *left = nullptr;
    Line *right = nullptr;
    Line *parent = nullptr;
    int height = 1, size = 1;

    Line(ID key, const string &value, const string &writer)
        : id(key), text(value), author(writer) {}
};

inline int height(Line *n) {
    return n ? n->height : 0;
}

inline int count(Line *n) {
    return n ? n->size : 0;
}

inline void refresh(Line *n) {
    int a = height(n->left), b = height(n->right);
    n->height = 1 + (a > b ? a : b);
    n->size = 1 + count(n->left) + count(n->right);
    if (n->left) {
        n->left->parent = n;
    }
    if (n->right) {
        n->right->parent = n;
    }
}

inline Line *rotateLeft(Line *root) {
    Line *pivot = root->right;
    pivot->parent = root->parent;
    root->right = pivot->left;
    pivot->left = root;
    refresh(root);
    refresh(pivot);
    return pivot;
}

inline Line *rotateRight(Line *root) {
    Line *pivot = root->left;
    pivot->parent = root->parent;
    root->left = pivot->right;
    pivot->right = root;
    refresh(root);
    refresh(pivot);
    return pivot;
}

inline int balanceFactor(Line *node) {
    return height(node->left) - height(node->right);
}

inline Line *balance(Line *node) {
    refresh(node);
    if (balanceFactor(node) > 1) {
        if (balanceFactor(node->left) < 0) {
            node->left = rotateLeft(node->left);
        }
        return rotateRight(node);
    }
    if (balanceFactor(node) < -1) {
        if (balanceFactor(node->right) > 0) {
            node->right = rotateRight(node->right);
        }
        return rotateLeft(node);
    }
    return node;
}

enum Kind { InsertLine, DeleteLine, EditLine };

struct Op {
    Kind kind = InsertLine;
    ID id = 0, prev = 0;
    string oldText, newText, oldAuthor, author;
};

class Text {
    Line *root = nullptr;
    Map<ID, Line *> byID;

    static Line *insertAt(Line *n, int pos, Line *fresh) {
        if (!n) {
            return fresh;
        }
        int rank = count(n->left) + 1;
        if (pos <= rank) {
            n->left = insertAt(n->left, pos, fresh);
        } else {
            n->right = insertAt(n->right, pos - rank, fresh);
        }
        return balance(n);
    }

    static Line *detachFirst(Line *n, Line *&first) {
        if (!n->left) {
            first = n;
            return n->right;
        }
        n->left = detachFirst(n->left, first);
        return balance(n);
    }

    static Line *eraseAt(Line *n, int pos) {
        int rank = count(n->left) + 1;
        if (pos < rank) {
            n->left = eraseAt(n->left, pos);
        } else if (pos > rank) {
            n->right = eraseAt(n->right, pos - rank);
        } else {
            Line *left = n->left;
            Line *right = n->right;
            delete n;
            if (!right) {
                return left;
            }
            if (!left) {
                return right;
            }
            right = detachFirst(right, n);
            n->left = left;
            n->right = right;
        }
        return balance(n);
    }

    static void destroy(Line *n) {
        if (n) {
            destroy(n->left);
            destroy(n->right);
            delete n;
        }
    }

    template <class F> static void walk(Line *n, F &visit) {
        if (n) {
            walk(n->left, visit);
            visit(n);
            walk(n->right, visit);
        }
    }

    void verify(Line *n, Line *parent, const string &name) const {
        if (!n) {
            return;
        }
        string detail = name + ", node L" + num(n->id);
        invariant(n->parent == parent, "avl-parent", detail);
        int diff = height(n->left) - height(n->right);
        invariant(diff >= -1 && diff <= 1, "avl-balance",
                  detail + ", balance factor " + to_string(diff));
        int a = height(n->left), b = height(n->right);
        invariant(n->height == 1 + (a > b ? a : b) &&
                      n->size == 1 + count(n->left) + count(n->right),
                  "avl-metadata", detail);
        invariant(find(n->id) == n, "line-map", detail);
        verify(n->left, n, name);
        verify(n->right, n, name);
    }

public:
    ~Text() {
        destroy(root);
    }

    int size() const {
        return count(root);
    }

    Line *find(ID id) const {
        auto p = byID.find(id);
        return p ? *p : nullptr;
    }

    template <class F> void each(F visit) const {
        walk(root, visit);
    }

    Line *select(int pos) const {
        Line *n = root;
        while (n) {
            int rank = count(n->left) + 1;
            if (pos == rank) {
                return n;
            }
            if (pos < rank) {
                n = n->left;
            } else {
                pos -= rank;
                n = n->right;
            }
        }
        return nullptr;
    }

    static int rank(Line *n) {
        int pos = 1 + count(n->left);
        while (n->parent) {
            if (n == n->parent->right) {
                pos += 1 + count(n->parent->left);
            }
            n = n->parent;
        }
        return pos;
    }

    void insert(int pos, ID id, const string &text, const string &author) {
        Line *node = new Line(id, text, author);
        byID.put(id, node);
        root = insertAt(root, pos, node);
        root->parent = nullptr;
    }

    void apply(const Op &op, bool undo = false) {
        bool add = undo ? op.kind == DeleteLine : op.kind == InsertLine;
        bool del = undo ? op.kind == InsertLine : op.kind == DeleteLine;
        if (add) {
            Line *anchor = find(op.prev);
            invariant(!op.prev || anchor, "replay-anchor", "L" + num(op.prev));
            insert(anchor ? rank(anchor) + 1 : 1, op.id, undo ? op.oldText : op.newText,
                   undo ? op.oldAuthor : op.author);
            return;
        }
        Line *n = find(op.id);
        invariant(n != nullptr, "replay-line", "L" + num(op.id));
        if (del) {
            int pos = rank(n);
            byID.erase(op.id);
            root = eraseAt(root, pos);
            if (root) {
                root->parent = nullptr;
            }
        } else {
            n->text = undo ? op.oldText : op.newText;
            n->author = undo ? op.oldAuthor : op.author;
        }
    }

    void check(const string &name) const {
        verify(root, nullptr, name);
        invariant(byID.size() == size(), "line-map-size", name);
    }
};
#endif
