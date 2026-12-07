#include "engine.hpp"

void Engine::edit(const string &author, const string &verb, const string &position,
                  const string &input) {
    Entry *n = current();
    Doc &d = *n->doc;
    require(author.size() <= 16 && word(author), "invalid author \"" + author + "\"");
    string value = input;
    int lines = d.text.size();
    bool adding = verb == "add" || verb == "insert" || verb == "embed";
    if (verb == "embed") {
        require(targetName(input), "invalid name \"" + input + "\"");
        Entry *dest = target(n, input);
        if (dest) {
            Array<int> route = embeds.path(dest->doc->slot, d.slot);
            if (route.size()) {
                throw string("embed rejected, it would create a cycle") + cycleText(route);
            }
        }
        value = "{{embed:" + input + "}}";
    }
    require(characters(value) <= 200, "line text is longer than 200 characters");
    if (adding) {
        require(lines < 5000, "limit of 5000 lines per document reached");
    }
    bool append = verb == "add" || verb == "embed";
    bool negative = !append && position.size() > 1 && position[0] == '-';
    ID pos = append ? static_cast<ID>(lines) + 1 : number(negative ? position.substr(1) : position);
    string shown = negative ? position : num(pos);
    string detail = " (the document has " + plural(lines, "line", "lines");
    if (adding) {
        require(!negative && pos >= 1 && pos <= static_cast<ID>(lines) + 1,
                "cannot insert at line " + shown + detail + "; use 1 to " + num(lines + 1) + ")");
    } else {
        require(!negative && pos >= 1 && pos <= static_cast<ID>(lines),
                "line " + shown + " does not exist" + detail + ")");
    }
    int at = static_cast<int>(pos);
    Op op;
    op.kind = adding ? InsertLine : (verb == "delete" ? DeleteLine : EditLine);
    op.author = author;
    if (adding) {
        op.id = nextLine;
    } else {
        Line *old = d.text.select(at);
        op.id = old->id;
        op.oldText = old->text;
        op.oldAuthor = old->author;
    }
    if (op.kind != EditLine && at > 1) {
        op.prev = d.text.select(at - 1)->id;
    }
    op.newText = value;
    d.text.apply(op);
    d.staged.push(op);
    if (adding) {
        ++nextLine;
    }
    out << "staged " << (adding ? "InsertLine" : (op.kind == EditLine ? "EditLine" : "DeleteLine"))
        << "(L" << op.id << ")\n";
    if (op.kind != DeleteLine) {
        blocklist.scan(value, at, &out, true);
    }
}

void Engine::save() {
    Entry *n = current();
    Doc &d = *n->doc;
    int count = d.staged.size();
    if (!count) {
        out << "nothing to save\n";
        return;
    }
    Refs refs = d.refs;
    Refs missing = d.missing;
    Graph candidateLinks = links, candidateEmbeds = embeds;
    for (int i = 0; i < count; ++i) {
        Refs delta = referenceDelta(d.staged.get(i));
        Edges changed[2];
        for (int j = 0; j < delta.size(); ++j) {
            const Ref &ref = delta[j];
            alter(refs, ref.target, ref.embed, ref.count);
            Entry *dest = target(n, ref.target);
            if (!dest) {
                alter(missing, ref.target, ref.embed, ref.count);
                continue;
            }
            Edges &batch = changed[ref.embed];
            int slot = dest->doc->slot;
            int at = edgeIndex(batch, slot);
            if (at < 0) {
                batch.push({slot, ref.count});
            } else {
                batch[at].count += ref.count;
            }
        }
        for (int type = 0; type < 2; ++type) {
            Graph &graph = type ? candidateEmbeds : candidateLinks;
            for (int j = 0; j < changed[type].size(); ++j) {
                Edge deltaEdge = changed[type][j];
                int at = edgeIndex(graph.out[d.slot], deltaEdge.slot);
                int old = at < 0 ? 0 : graph.out[d.slot][at].count;
                graph.set(d.slot, deltaEdge.slot, old + deltaEdge.count);
            }
        }
    }
    checkNewCycles(candidateEmbeds, embeds, "save rejected, it would create an embed cycle");
    for (int i = 0; i < count; ++i) {
        indexOp(index, d.file, d.staged.get(i));
    }
    links = candidateLinks;
    embeds = candidateEmbeds;
    d.refs.swap(refs);
    d.missing.swap(missing);
    Commit *previous = d.head;
    d.head = history.make(previous, now(), &d.staged);
    history.release(previous);
    d.modified = now();
    out << "saved c" << d.head->id << " (" << plural(count, "op", "ops") << ")\n";
}

void Engine::discard() {
    Doc &d = *current()->doc;
    int count = d.staged.size();
    if (!count) {
        out << "nothing to discard\n";
        return;
    }
    for (int i = count - 1; i >= 0; --i) {
        d.text.apply(d.staged.get(i), true);
    }
    Ring<Op> old;
    old.swap(d.staged);
    out << "discarded " << plural(count, "staged op", "staged ops") << "\n";
}

void Engine::display(Entry *n, int depth, bool active[50], int &blocked) {
    Doc &d = *n->doc;
    active[d.slot] = true;
    int line = 0;
    Array<Line *> lines = d.text.lines();
    for (int i = 0; i < lines.size(); ++i) {
        Line *l = lines[i];
        ++line;
        if (!depth) {
            out << line << " ";
            if (blocklist.scan(l->text, line, nullptr, false)) {
                ++blocked;
            }
        } else {
            out << string(static_cast<string::size_type>(4 * depth), ' ');
        }
        out << "[" << l->author << "] " << l->text << "\n";
        if (depth >= 8) {
            continue;
        }
        Array<Mark> marks = markup(l->text);
        for (int m = 0; m < marks.size(); ++m) {
            if (!marks[m].embed) {
                continue;
            }
            Entry *child = target(n, marks[m].target);
            if (!child) {
                continue;
            }
            if (active[child->doc->slot]) {
                out << string(4 * (depth + 1), ' ') << "[embed cycle skipped]\n";
            } else {
                display(child, depth + 1, active, blocked);
            }
        }
    }
    active[d.slot] = false;
    if (!depth) {
        out << n->name << " | head c" << d.head->id << " | " << plural(line, "line", "lines")
            << " | staged " << d.staged.size() << " | links out " << links.out[d.slot].size()
            << " | backlinks " << links.in[d.slot].size() << " | blocked " << blocked << "\n";
    }
}

void Engine::authors() {
    Array<string> order;
    Map<string, int> counts;
    Array<Line *> lines = current()->doc->text.lines();
    for (int i = 0; i < lines.size(); ++i) {
        Line *l = lines[i];
        int *seen = counts.find(l->author);
        if (seen) {
            ++*seen;
        } else {
            counts.put(l->author, 1);
            order.push(l->author);
        }
    }
    for (int i = 0; i < order.size(); ++i) {
        out << order[i] << " " << plural(*counts.find(order[i]), "line", "lines") << "\n";
    }
}

void Engine::log() {
    for (Commit *c = current()->doc->head; c; c = c->parent[0]) {
        out << "c" << c->id << " t=" << c->tick << " depth " << c->depth;
        if (!c->parent[0]) {
            out << " root\n";
            continue;
        }
        out << " ops " << c->ops.size() << "  authors ";
        Map<string, bool> seen;
        for (int i = 0; i < c->ops.size(); ++i) {
            const string &name = c->ops.get(i).author;
            if (seen.find(name)) {
                continue;
            }
            if (seen.size()) {
                out << ", ";
            }
            out << name;
            seen.put(name, true);
        }
        out << "\n";
    }
}

void Engine::view(const string &id) {
    Entry *n = current();
    Commit *c = n->doc->head;
    while (c && "c" + num(c->id) != id) {
        c = c->parent[0];
    }
    require(c != nullptr, id + " is not in the first-parent history of " + n->name);
    Text snapshot;
    replay(c, snapshot);
    out << "view " << id << " (read-only, " << plural(snapshot.size(), "line", "lines") << ")\n";
    int pos = 0;
    Array<Line *> lines = snapshot.lines();
    for (int i = 0; i < lines.size(); ++i) {
        out << ++pos << " [" << lines[i]->author << "] " << lines[i]->text << "\n";
    }
}

void Engine::common(Entry *a, Entry *b) {
    Common result = history.common(a->doc->head, b->doc->head);
    require(result.best != nullptr, a->name + " and " + b->name + " share no common ancestor");
    out << "common ancestor: c" << result.best->id << " (depth " << result.best->depth << ")\n";
    for (int i = 0; i < 2; ++i) {
        Array<Commit *> &unique = result.only[i];
        out << (i ? b : a)->name << " is " << plural(unique.size(), "commit", "commits")
            << " ahead";
        if (unique.size()) {
            out << " (";
            for (int j = 0; j < unique.size(); ++j) {
                out << (j ? ", " : "") << "c" << unique[j]->id;
            }
            out << ")";
        }
        out << "\n";
    }
}
