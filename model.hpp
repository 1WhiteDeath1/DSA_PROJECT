#pragma once
#include "text.hpp"
#include "filters.hpp"
#include "index.hpp"

struct Commit : Tracked {
    ID id = 0, tick = 0, stampA = 0, stampB = 0;
    int depth = 0, refs = 0;
    Commit *parent[2] = {};
    Ring<Op> ops;
    Filter bloom;
};

inline void replay(Commit *c, Text &result) {
    Stack<Commit *> history;
    for (; c; c = c->parent[0]) {
        history.push(c);
    }
    while (history.size()) {
        c = history.pop();
        for (int i = 0; i < c->ops.size(); ++i) {
            result.apply(c->ops.get(i));
        }
    }
}

struct Common {
    Commit *best = nullptr;
    Array<Commit *> only[2];
};

class History {
    Map<ID, Commit *> byID;
    ID nextID = 1, stamp = 0;

    static void mark(Commit *head, ID tag, bool second, Array<Commit *> &reached) {
        Stack<Commit *> todo;
        todo.push(head);
        while (todo.size()) {
            Commit *c = todo.pop();
            ID &seen = second ? c->stampB : c->stampA;
            if (seen == tag) {
                continue;
            }
            seen = tag;
            reached.push(c);
            for (int i = 1; i >= 0; --i) {
                if (c->parent[i]) {
                    todo.push(c->parent[i]);
                }
            }
        }
    }

public:
    Commit *make(Commit *parent, ID tick, Ring<Op> *staged = nullptr) {
        Commit *c = new Commit;
        c->id = nextID++;
        c->tick = tick;
        c->refs = 1;
        if (parent) {
            c->parent[0] = parent;
            c->depth = parent->depth + 1;
            c->bloom = parent->bloom;
            ++parent->refs;
        }
        if (staged) {
            c->ops.swap(*staged);
            for (int i = 0; i < c->ops.size(); ++i) {
                Array<string> words = tokens(c->ops.get(i).newText);
                for (int w = 0; w < words.size(); ++w) {
                    c->bloom.probe(words[w], 1);
                }
            }
        }
        byID.put(c->id, c);
        return c;
    }

    void release(Commit *c) {
        Stack<Commit *> pending;
        if (c) {
            pending.push(c);
        }
        while (pending.size()) {
            c = pending.pop();
            if (--c->refs) {
                continue;
            }
            for (Commit *p : c->parent) {
                if (p) {
                    pending.push(p);
                }
            }
            byID.erase(c->id);
            delete c;
        }
    }

    Common common(Commit *a, Commit *b) {
        Common result;
        Array<Commit *> reached[2];
        ++stamp;
        mark(a, stamp, false, reached[0]);
        mark(b, stamp, true, reached[1]);
        for (int side = 0; side < 2; ++side) {
            for (int j = 0; j < reached[side].size(); ++j) {
                Commit *c = reached[side][j];
                if (c->stampA != stamp || c->stampB != stamp) {
                    result.only[side].push(c);
                } else if (!result.best || c->depth > result.best->depth ||
                           (c->depth == result.best->depth && c->id < result.best->id)) {
                    result.best = c;
                }
            }
        }
        return result;
    }

    void check(Map<ID, int> &expected) const {
        Array<MapItem<ID, Commit *>> commits = byID.items();
        for (int k = 0; k < commits.size(); ++k) {
            Commit *c = commits[k].value;
            int depth = -1;
            for (Commit *p : c->parent) {
                if (p) {
                    invariant(byID.find(p->id) && *byID.find(p->id) == p && p->id < c->id,
                              "dag-parent", "c" + num(c->id));
                    int *refs = expected.find(p->id);
                    expected.put(p->id, refs ? *refs + 1 : 1);
                    if (p->depth > depth) {
                        depth = p->depth;
                    }
                }
            }
            invariant(c->depth == depth + 1, "dag-depth", "c" + num(c->id));
        }
        Array<MapItem<ID, int>> counts = expected.items();
        for (int k = 0; k < counts.size(); ++k) {
            ID id = counts[k].key;
            Commit **p = byID.find(id);
            invariant(p && (*p)->refs == counts[k].value, "dag-refcount", "c" + num(id));
        }
        invariant(expected.size() == byID.size(), "dag-reachability", "commit registry");
    }
};

struct Ref {
    string target;
    bool embed = false;
    int count = 0;
};

using Refs = Array<Ref>;

inline bool targetName(const string &s) {
    if (s.empty()) {
        return false;
    }
    if (s[0] != '/') {
        return validName(s) && s != ".." && s != ".";
    }
    for (string::size_type pos = 1;;) {
        string::size_type slash = s.find('/', pos);
        string part = s.substr(pos, slash == string::npos ? slash : slash - pos);
        if (!validName(part) || part == "." || part == "..") {
            return false;
        }
        if (slash == string::npos) {
            return true;
        }
        pos = slash + 1;
    }
}

struct Mark {
    string target;
    bool embed;
};

inline Array<Mark> markup(const string &text) {
    Array<Mark> marks;
    for (string::size_type i = 0; i < text.size(); ++i) {
        bool embed = text.compare(i, 8, "{{embed:") == 0;
        if (!embed && text.compare(i, 2, "[[") != 0) {
            continue;
        }
        string::size_type begin = i + (embed ? 8 : 2);
        string::size_type end = text.find(embed ? "}}" : "]]", begin);
        if (end == string::npos) {
            continue;
        }
        string target = text.substr(begin, end - begin);
        if (!targetName(target)) {
            continue;
        }
        marks.push({target, embed});
        i = end + 1;
    }
    return marks;
}

inline int refIndex(const Refs &refs, const string &target, bool embed) {
    for (int i = 0; i < refs.size(); ++i) {
        if (refs[i].target == target && refs[i].embed == embed) {
            return i;
        }
    }
    return -1;
}

inline void alter(Refs &refs, const string &target, bool embed, int delta) {
    int i = refIndex(refs, target, embed);
    if (i < 0) {
        refs.push({target, embed, delta});
        return;
    }
    refs[i].count += delta;
    if (!refs[i].count) {
        refs.erase(i);
    }
}

inline Refs referenceDelta(const Op &op) {
    Refs delta;
    Array<Mark> before = markup(op.oldText);
    for (int i = 0; i < before.size(); ++i) {
        alter(delta, before[i].target, before[i].embed, -1);
    }
    Array<Mark> after = markup(op.newText);
    for (int i = 0; i < after.size(); ++i) {
        alter(delta, after[i].target, after[i].embed, 1);
    }
    return delta;
}

struct Doc : Tracked {
    ID file = 0, modified = 0;
    int slot = -1;
    bool starred = false;
    Text text;
    Ring<Op> staged;
    Commit *head = nullptr;
    Refs refs;
    Refs missing;
};

struct Entry : Tracked {
    string name, path;
    Entry *parent = nullptr;
    Array<Entry *> children;
    Doc *doc = nullptr;
    ID order = 0;
    bool live = true;

    ~Entry() {
        delete doc;
    }
};

struct BinItem {
    ID id;
    Entry *node;
    Entry *original;
    string from;
};

inline string joined(const string &parent, const string &name) {
    return parent == "/" ? "/" + name : parent + "/" + name;
}

struct Edge {
    int slot = 0, count = 0;
};

using Edges = Array<Edge>;

inline int edgeIndex(const Edges &edges, int slot) {
    for (int i = 0; i < edges.size(); ++i) {
        if (edges[i].slot == slot) {
            return i;
        }
    }
    return -1;
}

inline void setEdge(Edges &edges, int slot, int count) {
    int i = edgeIndex(edges, slot);
    if (i < 0) {
        if (count) {
            edges.push({slot, count});
        }
    } else if (!count) {
        edges.erase(i);
    } else {
        edges[i].count = count;
    }
}

struct Frame {
    int at, next;
};

struct Graph {
    Edges out[50], in[50];

    void set(int a, int b, int count) {
        setEdge(out[a], b, count);
        setEdge(in[b], a, count);
    }

    Array<int> path(int start, int goal) const {
        Stack<Frame> stack;
        int parent[50];
        for (int &p : parent) {
            p = -2;
        }
        parent[start] = -1;
        stack.push({start, 0});
        while (stack.size()) {
            Frame f = stack.pop();
            if (f.at == goal) {
                Stack<int> reverse;
                for (int p = goal; p != -1; p = parent[p]) {
                    reverse.push(p);
                }
                Array<int> route;
                while (reverse.size()) {
                    route.push(reverse.pop());
                }
                return route;
            }
            if (f.next == out[f.at].size()) {
                continue;
            }
            int child = out[f.at][f.next++].slot;
            stack.push(f);
            if (parent[child] == -2) {
                parent[child] = f.at;
                stack.push({child, 0});
            }
        }
        return {};
    }
};

inline void indexOp(Index &index, ID file, const Op &op) {
    Map<string, int> flags;
    Array<string> oldWords = tokens(op.oldText);
    for (int i = 0; i < oldWords.size(); ++i) {
        flags.put(oldWords[i], 1);
    }
    Array<string> newWords = tokens(op.newText);
    for (int i = 0; i < newWords.size(); ++i) {
        int *bits = flags.find(newWords[i]);
        flags.put(newWords[i], (bits ? *bits : 0) | 2);
    }
    Array<MapItem<string, int>> words = flags.items();
    for (int i = 0; i < words.size(); ++i) {
        if (words[i].value != 3) {
            index.update(words[i].key, {file, op.id}, words[i].value == 2);
        }
    }
}
