#include "engine.hpp"

namespace {
int digitOf(Posting row, int field, int shift) {
    return static_cast<int>(((field ? row.file : row.line) >> shift) & 255u);
}

void orderPostings(Array<Posting> &rows) {
    if (rows.size() < 2) {
        return;
    }
    Array<Posting> scratch = rows;
    for (int field = 0; field < 2; ++field) {
        for (int shift = 0; shift < 64; shift += 8) {
            int starts[256] = {};
            for (int i = 0; i < rows.size(); ++i) {
                ++starts[digitOf(rows[i], field, shift)];
            }
            int first = 0;
            for (int &count : starts) {
                int frequency = count;
                count = first;
                first += frequency;
            }
            for (int i = 0; i < rows.size(); ++i) {
                scratch[starts[digitOf(rows[i], field, shift)]++] = rows[i];
            }
            rows.swap(scratch);
        }
    }
}
}

void Engine::search(string term) {
    bool prefix = !term.empty() && term.back() == '*';
    if (prefix) {
        term.pop_back();
    }
    require(word(term), "search takes one word or a prefix ending in *");
    term = lower(term);
    bool passed[50] = {};
    int liveDocuments = 0, passedCount = 0;
    for (int i = 0; i < files.size(); ++i) {
        if (files[i]->live) {
            Doc &document = *files[i]->doc;
            ++liveDocuments;
            if (prefix || document.head->bloom.probe(term)) {
                passed[document.slot] = true;
                ++passedCount;
            }
        }
    }
    if (!passedCount) {
        out << "no matches\n";
        return;
    }
    int matches = 0, documents = 0;
    ID lastFile = 0;
    Array<Posting> gathered;
    Array<IndexHit> hits = index.scan(term, prefix);
    for (int h = 0; h < hits.size(); ++h) {
        const Array<Posting> &list = *hits[h].list;
        for (int i = 0; i < list.size(); ++i) {
            gathered.push(list[i]);
        }
    }
    if (prefix) {
        orderPostings(gathered);
    }
    for (int i = 0; i < gathered.size(); ++i) {
        if (i && !before(gathered[i - 1], gathered[i])) {
            continue;
        }
        Posting p = gathered[i];
        Entry **hit = byFile.find(p.file);
        if (!hit || !passed[(*hit)->doc->slot]) {
            continue;
        }
        Entry *entry = *hit;
        Line *line = entry->doc->text.find(p.line);
        if (!line) {
            continue;
        }
        if (lastFile != p.file) {
            lastFile = p.file;
            ++documents;
        }
        ++matches;
        out << label(entry) << ":" << Text::rank(line) << " [" << line->author << "] " << line->text
            << "\n";
    }
    if (!matches) {
        out << "no matches\n";
        return;
    }
    out << plural(matches, "match", "matches") << " in "
        << plural(documents, "document", "documents") << " (bloom: ";
    if (prefix) {
        out << "skipped for prefix queries";
    } else {
        out << passedCount << " of " << plural(liveDocuments, "document", "documents") << " passed";
    }
    out << ")\n";
}

struct Visit {
    int at, distance;
};

void Engine::related(int hops) {
    int start = current()->doc->slot;
    bool seen[50] = {};

    Ring<Visit> queue;
    queue.push({start, 0});
    seen[start] = true;
    while (queue.size()) {
        Visit v = queue.pop();
        if (v.distance >= hops) {
            continue;
        }
        Edges &list = links.out[v.at];
        for (int i = 0; i < list.size(); ++i) {
            int dest = list[i].slot;
            if (seen[dest]) {
                continue;
            }
            seen[dest] = true;
            queue.push({dest, v.distance + 1});
            out << v.distance + 1 << " " << label(slots[dest]) << "\n";
        }
    }
}

namespace {
struct Shingles {
    Map<string, bool> exact;
    Array<string> words;
    Filter *filter = nullptr;

    ~Shingles() {
        delete filter;
    }

    void build(Entry *n) {
        string first, second;
        Array<Line *> lines = n->doc->text.lines();
        for (int l = 0; l < lines.size(); ++l) {
            Array<string> lineWords = tokens(lines[l]->text);
            for (int w = 0; w < lineWords.size(); ++w) {
                const string &third = lineWords[w];
                if (!first.empty()) {
                    string key = first + " " + second + " " + third;
                    if (!exact.find(key)) {
                        exact.put(key, true);
                        words.push(key);
                    }
                }
                first = second;
                second = third;
            }
        }
        if (!words.size()) {
            return;
        }
        filter = new Filter(10 * words.size(), 7);
        for (int i = 0; i < words.size(); ++i) {
            filter->probe(words[i], 1);
        }
    }
};

struct Fraction {
    int hits = 0, total = 1;
};

bool smaller(Fraction a, Fraction b) {
    return ID(a.hits) * b.total < ID(b.hits) * a.total;
}

int rounded(Fraction value) {
    return static_cast<int>((ID(200) * value.hits + value.total) / (ID(2) * value.total));
}

struct PairScore {
    Entry *a;
    Entry *b;
    Fraction approx, exact;
    int visit;
};

struct LessScore {
    bool operator()(const PairScore &a, const PairScore &b) const {
        if (smaller(a.approx, b.approx)) {
            return true;
        }
        if (smaller(b.approx, a.approx)) {
            return false;
        }
        return a.visit > b.visit;
    }
};

void measure(Shingles &a, Shingles &b, Fraction &approx, Fraction &exact) {
    int hits = 0, real = 0;
    for (int i = 0; i < a.words.size(); ++i) {
        const string &key = a.words[i];
        if (b.filter->probe(key)) {
            ++hits;
        }
        if (b.exact.find(key)) {
            ++real;
        }
    }
    Fraction estimated{hits, a.words.size()}, actual{real, a.words.size()};
    if (smaller(approx, estimated)) {
        approx = estimated;
    }
    if (smaller(exact, actual)) {
        exact = actual;
    }
}
}

void Engine::similar(int k, int threshold) {
    require(k > 0 && threshold <= 100, "similar needs a positive k and a percentage from 0 to 100");
    Shingles sets[50];
    for (int i = 0; i < files.size(); ++i) {
        if (files[i]->live) {
            sets[i].build(files[i]);
        }
    }
    BoundedHeap<PairScore, LessScore> heap(k);
    int visit = 0;
    for (int i = 0; i < files.size(); ++i) {
        for (int j = i + 1; j < files.size(); ++j) {
            if (!sets[i].filter || !sets[j].filter) {
                continue;
            }
            PairScore row{files[i], files[j], {}, {}, visit++};
            measure(sets[i], sets[j], row.approx, row.exact);
            measure(sets[j], sets[i], row.approx, row.exact);
            if (!smaller(row.approx, {threshold, 100})) {
                heap.offer(row);
            }
        }
    }
    if (!heap.size()) {
        out << "no pairs at or above " << threshold << "%\n";
        return;
    }
    Stack<PairScore> descending;
    while (heap.size()) {
        descending.push(heap.pop());
    }
    out << "rank  A  B  bloom  exact  note\n";
    int rank = 0;
    while (descending.size()) {
        PairScore row = descending.pop();
        out << ++rank << "  " << label(row.a) << "  " << label(row.b) << "  " << rounded(row.approx)
            << "%  " << rounded(row.exact) << "%";
        Commit *shared = forkPoint[row.a->doc->slot][row.b->doc->slot];
        if (shared) {
            out << "  fork-related (LCA c" << shared->id << ")";
        }
        out << "\n";
    }
}
