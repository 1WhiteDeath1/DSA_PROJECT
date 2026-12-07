#include "engine.hpp"

Engine::Engine(ostream &stream) : out(stream) {
    root.name = "root";
    root.path = "/";
    trash.name = "Recycle Bin";
    trash.live = false;
    paths.put("/", &root);
}

Engine::~Engine() {
    for (int i = 0; i < root.children.size(); ++i) {
        destroy(root.children[i], false);
    }
    for (int i = 0; i < trash.children.size(); ++i) {
        destroy(trash.children[i], false);
    }
}

Entry *Engine::resolve(const string &path) const {
    string absolute = path.empty() ? "" : (path[0] == '/' ? path : joined(folder->path, path));
    Entry **hit = paths.find(absolute);
    if (hit) {
        return *hit;
    }
    Entry *cursor = !path.empty() && path[0] == '/' ? const_cast<Entry *>(&root) : folder;
    for (string::size_type p = 0; p < path.size();) {
        string::size_type end = path.find('/', p);
        string part = path.substr(p, end == string::npos ? end : end - p);
        if (!part.empty() && part != ".") {
            if (cursor->doc) {
                return nullptr;
            }
            if (part == "..") {
                require(cursor != &root, "already at the root");
                cursor = cursor->parent;
            } else {
                Entry **child = paths.find(joined(cursor->path, part));
                if (!child) {
                    return nullptr;
                }
                cursor = *child;
            }
        }
        if (end == string::npos) {
            break;
        }
        p = end + 1;
    }
    return path.empty() ? nullptr : cursor;
}

Entry *Engine::document(const string &name) const {
    Entry *n = resolve(name);
    require(n != nullptr, name + " does not exist");
    require(n->doc != nullptr, name + " is a folder, not a document");
    return n;
}

Entry *Engine::current() const {
    require(opened != nullptr, "no document is open");
    return opened;
}

Entry *Engine::target(Entry *source, const string &name) const {
    string key = name[0] == '/' ? name : joined(source->parent->path, name);
    Entry **p = paths.find(key);
    return p && (*p)->doc ? *p : nullptr;
}

string Engine::label(Entry *n) const {
    return n->parent == (opened ? opened->parent : folder) ? n->name : n->path;
}

string Engine::prompt() const {
    Stack<string> reversed;
    for (Entry *p = folder; p != &root; p = p->parent) {
        reversed.push(p->name);
    }
    Array<string> parts;
    while (reversed.size()) {
        parts.push(reversed.pop());
    }
    if (opened) {
        parts.push(opened->name);
    }
    string full = "root";
    for (int i = 0; i < parts.size(); ++i) {
        full += " > " + parts[i];
    }
    if (full.size() <= 40) {
        return full + " $ ";
    }
    string tail = parts[parts.size() - 1];
    for (int i = parts.size() - 2; i >= 0; --i) {
        string candidate = parts[i] + " > " + tail;
        if (13 + candidate.size() > 40) {
            break;
        }
        tail = candidate;
    }
    return "root > ... > " + tail + " $ ";
}

void Engine::attach(Entry *parent, Entry *n) {
    n->parent = parent;
    int i = 0;
    while (i < parent->children.size() && parent->children[i]->order < n->order) {
        ++i;
    }
    parent->children.insert(i, n);
}

void Engine::detach(Entry *n) {
    Array<Entry *> &children = n->parent->children;
    for (int i = 0; i < children.size(); ++i) {
        if (children[i] == n) {
            children.erase(i);
            break;
        }
    }
}

void Engine::publish(Entry *n, bool live) {
    n->live = live;
    if (live) {
        n->path = joined(n->parent->path, n->name);
        paths.put(n->path, n);
    } else {
        paths.erase(n->path);
    }
    for (int i = 0; i < n->children.size(); ++i) {
        publish(n->children[i], live);
    }
}

void Engine::destroy(Entry *n, bool purge) {
    for (int i = 0; i < n->children.size(); ++i) {
        destroy(n->children[i], purge);
    }
    if (n->doc) {
        Doc &d = *n->doc;
        if (purge) {
            index.purge(d.file);
            byFile.erase(d.file);
            for (int i = 0; i < files.size(); ++i) {
                if (files[i] == n) {
                    files.erase(i);
                    break;
                }
            }
        }
        slots[d.slot] = nullptr;
        for (int i = 0; i < 50; ++i) {
            forkPoint[i][d.slot] = nullptr;
            forkPoint[d.slot][i] = nullptr;
        }
        history.release(d.head);
    }
    delete n;
}

void Engine::sync(Entry *source, const Refs &refs, Graph &link, Graph &embed) const {
    int totals[2][50] = {};
    int slot = source->doc->slot;
    if (source->live) {
        for (int i = 0; i < refs.size(); ++i) {
            Entry *dest = target(source, refs[i].target);
            if (dest) {
                totals[refs[i].embed][dest->doc->slot] += refs[i].count;
            }
        }
    }
    for (int type = 0; type < 2; ++type) {
        Graph &graph = type ? embed : link;
        Edges &outgoing = graph.out[slot];
        for (int i = outgoing.size() - 1; i >= 0; --i) {
            int dest = outgoing[i].slot;
            graph.set(slot, dest, totals[type][dest]);
        }
    }
    if (source->live) {
        for (int i = 0; i < refs.size(); ++i) {
            Entry *dest = target(source, refs[i].target);
            if (dest) {
                int d = dest->doc->slot;
                (refs[i].embed ? embed : link).set(slot, d, totals[refs[i].embed][d]);
            }
        }
    }
}

void Engine::syncAll() {
    for (int i = 0; i < files.size(); ++i) {
        Entry *source = files[i];
        Doc &d = *source->doc;
        sync(source, d.refs, links, embeds);
        Refs missing;
        if (source->live) {
            for (int j = 0; j < d.refs.size(); ++j) {
                const Ref &ref = d.refs[j];
                if (!target(source, ref.target)) {
                    missing.push(ref);
                }
            }
        }
        d.missing.swap(missing);
    }
}

string Engine::cycleText(const Array<int> &route) const {
    string text = "\n  ";
    for (int i = 0; i < route.size(); ++i) {
        text += label(slots[route[i]]) + " -> ";
    }
    return text + label(slots[route[0]]);
}

void Engine::checkNewCycles(const Graph &graph, const Graph &old, const string &reason) const {
    for (int a = 0; a < 50; ++a) {
        for (int i = 0; i < graph.out[a].size(); ++i) {
            int b = graph.out[a][i].slot;
            if (edgeIndex(old.out[a], b) >= 0) {
                continue;
            }
            Array<int> route = graph.path(b, a);
            if (route.size()) {
                throw reason + cycleText(route);
            }
        }
    }
}

void Engine::create(const string &name, bool isFolder, Entry *source) {
    Entry *parent = source ? source->parent : folder;
    require(validName(name) && name != "." && name != "..", "invalid name \"" + name + "\"");
    require(!paths.find(joined(parent->path, name)), name + " already exists in " + parent->path);
    if (!isFolder) {
        require(files.size() < 50, "limit of 50 documents reached");
    }
    if (source) {
        require(!source->doc->staged.size(),
                source->name + " has staged changes; save or discard first");
    }
    Entry *n = new Entry;
    n->name = name;
    n->order = nextOrder;
    attach(parent, n);
    publish(n, true);
    if (isFolder) {
        ++nextOrder;
        return;
    }
    n->doc = new Doc;
    Doc &d = *n->doc;
    d.file = nextFile;
    d.modified = now();
    for (int i = 0; i < 50; ++i) {
        if (!slots[i]) {
            slots[i] = n;
            d.slot = i;
            break;
        }
    }
    files.push(n);
    byFile.put(d.file, n);
    if (source) {
        d.refs = source->doc->refs;
        d.head = source->doc->head;
        ++d.head->refs;
        Array<Line *> copied = source->doc->text.lines();
        for (int i = 0; i < copied.size(); ++i) {
            Line *l = copied[i];
            d.text.insert(d.text.size() + 1, l->id, l->text, l->author);
        }
    }
    Graph oldLink = links, oldEmbed = embeds;
    syncAll();
    try {
        checkNewCycles(embeds, oldEmbed, "creation rejected, it would create an embed cycle");
    } catch (const string &) {
        links = oldLink;
        embeds = oldEmbed;
        detach(n);
        publish(n, false);
        destroy(n, true);
        syncAll();
        throw;
    }
    if (source) {
        Array<Line *> lines = d.text.lines();
        for (int i = 0; i < lines.size(); ++i) {
            Array<string> words = tokens(lines[i]->text);
            for (int w = 0; w < words.size(); ++w) {
                index.update(words[w], {d.file, lines[i]->id}, true);
            }
        }
        for (int i = 0; i < 50; ++i) {
            if (slots[i] && i != d.slot) {
                Commit *ancestor =
                    i == source->doc->slot ? d.head : forkPoint[source->doc->slot][i];
                forkPoint[d.slot][i] = ancestor;
                forkPoint[i][d.slot] = ancestor;
            }
        }
    } else {
        d.head = history.make(nullptr, now());
    }
    ++nextOrder;
    ++nextFile;
    out << "created " << name << " (F" << d.file << ")";
    if (source) {
        out << " as a fork of " << source->name << " at c" << d.head->id;
    }
    out << "\n";
}

static bool inside(Entry *n, Entry *ancestor) {
    for (; n; n = n->parent) {
        if (n == ancestor) {
            return true;
        }
    }
    return false;
}

void Engine::remove(Entry *n) {
    require(n != &root && !inside(folder, n), "cannot remove the current folder or its ancestor");
    for (int i = 0; i < files.size(); ++i) {
        if (inside(files[i], n)) {
            require(!files[i]->doc->staged.size(),
                    files[i]->name + " has staged changes; save or discard first");
        }
    }
    bin.push({nextBin, n, n->parent, n->parent->path});
    if (opened && inside(opened, n)) {
        opened = nullptr;
    }
    publish(n, false);
    detach(n);
    attach(&trash, n);
    syncAll();
    out << "moved " << n->name << (n->doc ? "" : "/") << " to the recycle bin as item " << nextBin++
        << "\n";
}

void Engine::restore(ID id) {
    int i = 0;
    while (i < bin.size() && bin[i].id != id) {
        ++i;
    }
    require(i < bin.size(), "the bin has no item " + num(id));
    BinItem item = bin[i];
    Entry *n = item.node;
    Entry *parent = item.original->live ? item.original : &root;
    string old = n->name;
    string suffix = ext(old), base = old.substr(0, old.size() - suffix.size());
    while (paths.find(joined(parent->path, base + suffix))) {
        base += "_restored";
    }
    n->name = base + suffix;
    detach(n);
    attach(parent, n);
    publish(n, true);
    Graph oldLink = links, oldEmbed = embeds;
    syncAll();
    try {
        checkNewCycles(embeds, oldEmbed, "restore rejected, it would create an embed cycle");
    } catch (const string &) {
        links = oldLink;
        embeds = oldEmbed;
        publish(n, false);
        detach(n);
        attach(&trash, n);
        n->name = old;
        syncAll();
        throw;
    }
    bin.erase(i);
    out << "restored " << n->path;
    if (n->name != old) {
        out << " (";
        if (!item.original->live) {
            out << "its folder is not available; ";
        }
        out << old << " was taken)";
    } else if (!item.original->live) {
        out << " (its folder " << item.from << " is not available)";
    }
    out << "\n";
}

void Engine::emptyBin() {
    if (!bin.size()) {
        out << "the bin is empty\n";
        return;
    }
    int items = bin.size(), before = files.size();
    while (trash.children.size()) {
        destroy(trash.children.pop(), true);
    }
    while (bin.size()) {
        bin.pop();
    }
    out << "emptied the bin: " << plural(items, "item", "items") << " deleted permanently, "
        << plural(before - files.size(), "document", "documents") << " freed\n";
}

static ID bytes(Entry *n) {
    ID size = 0;
    Array<Line *> lines = n->doc->text.lines();
    for (int i = 0; i < lines.size(); ++i) {
        size += lines[i]->text.size() + 1;
    }
    return size;
}

void Engine::properties(Entry *n) {
    require(n->doc != nullptr, "only files have properties");
    Doc &d = *n->doc;
    out << "name: " << n->name << "\nextension: " << ext(n->name) << "\nlines: " << d.text.size()
        << "\nsize: " << bytes(n) << " bytes\nlast modified: t=" << d.modified
        << "\nstarred: " << (d.starred ? "yes" : "no") << "\n";
}

struct Row {
    Entry *n;
    int group;
    string key;
    ID value;
};

struct RowOrder {
    string key;
    bool descending;

    bool operator()(const Row &a, const Row &b) const {
        if (a.group != b.group) {
            return a.group < b.group;
        }
        if (a.group == 1) {
            return a.key < b.key;
        }
        if (key == "size" || key == "modified") {
            return descending ? a.value > b.value : a.value < b.value;
        }
        return descending ? a.key > b.key : a.key < b.key;
    }
};

void Engine::list(const string &key, bool descending) {
    Array<Row> rows;
    for (int i = 0; i < folder->children.size(); ++i) {
        Entry *n = folder->children[i];
        Row r{n, n->doc ? (n->doc->starred ? 0 : 2) : 1, lower(n->name), 0};
        if (n->doc) {
            if (key == "ext") {
                r.key = lower(ext(n->name));
            }
            if (key == "size") {
                r.value = bytes(n);
            }
            if (key == "modified") {
                r.value = n->doc->modified;
            }
        }
        rows.push(r);
    }
    stableSort(rows, RowOrder{key, descending});
    for (int i = 0; i < rows.size(); ++i) {
        Entry *n = rows[i].n;
        out << (n->doc && n->doc->starred ? "* " : "  ") << n->name;
        if (n->doc) {
            out << "  " << plural(n->doc->text.size(), "line", "lines") << "  " << bytes(n)
                << " B  t=" << n->doc->modified;
        } else {
            out << "/";
        }
        out << "\n";
    }
}
