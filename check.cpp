#include "engine.hpp"

namespace {
string keyFor(ID file, ID line, const string &token) {
    return num(file) + ":" + num(line) + ":" + token;
}

void compareEdges(const Edges &got, const Edges &want, const string &name) {
    invariant(got.size() == want.size(), "graph-degree", name);
    for (int i = 0; i < want.size(); ++i) {
        int at = edgeIndex(got, want[i].slot);
        invariant(at >= 0 && got[at].count == want[i].count, "graph-multiplicity", name);
    }
}

void addReference(Graph &g, int a, int b) {
    int i = edgeIndex(g.out[a], b);
    int count = i < 0 ? 0 : g.out[a][i].count;
    g.set(a, b, count + 1);
}
}

void Engine::check() {
    index.check();
    blocklist.check();
    Graph rebuiltLinks, rebuiltEmbeds;
    Map<ID, int> heads;
    Map<string, bool> expectedPostings;
    for (int i = 0; i < files.size(); ++i) {
        Entry *n = files[i];
        Doc &d = *n->doc;
        invariant(byFile.find(d.file) && *byFile.find(d.file) == n && slots[d.slot] == n,
                  "file-map", n->name);
        if (n->live) {
            invariant(paths.find(n->path) && *paths.find(n->path) == n, "path-table", n->path);
        }
        d.text.check(n->name);
        invariant(d.head != nullptr, "missing-head", n->name);
        int *refs = heads.find(d.head->id);
        heads.put(d.head->id, refs ? *refs + 1 : 1);
        Text saved;
        replay(d.head, saved);
        Refs refsInText;
        Refs missingInText;
        Array<Line *> savedLines = saved.lines();
        for (int k = 0; k < savedLines.size(); ++k) {
            Line *l = savedLines[k];
            Array<string> words = tokens(l->text);
            for (int w = 0; w < words.size(); ++w) {
                const string &token = words[w];
                invariant(d.head->bloom.probe(token), "head-bloom", n->name + " " + token);
                expectedPostings.put(keyFor(d.file, l->id, token), true);
            }
            Array<Mark> marks = markup(l->text);
            for (int m = 0; m < marks.size(); ++m) {
                const string &name = marks[m].target;
                bool embed = marks[m].embed;
                alter(refsInText, name, embed, 1);
                Entry *dest = n->live ? target(n, name) : nullptr;
                if (dest) {
                    addReference(embed ? rebuiltEmbeds : rebuiltLinks, d.slot, dest->doc->slot);
                } else if (n->live) {
                    alter(missingInText, name, embed, 1);
                }
            }
        }
        invariant(refsInText.size() == d.refs.size(), "saved-references", n->name);
        invariant(missingInText.size() == d.missing.size(), "unresolved-size", n->name);
        for (int j = 0; j < d.missing.size(); ++j) {
            const Ref &ref = d.missing[j];
            int at = refIndex(missingInText, ref.target, ref.embed);
            invariant(at >= 0 && missingInText[at].count == ref.count, "unresolved-list",
                      n->name + " " + ref.target);
        }
        for (int j = 0; j < d.refs.size(); ++j) {
            const Ref &ref = d.refs[j];
            int at = refIndex(refsInText, ref.target, ref.embed);
            invariant(at >= 0 && refsInText[at].count == ref.count, "unresolved-or-resolved-count",
                      n->name + " " + ref.target);
        }
        for (int j = 0; j < d.staged.size(); ++j) {
            saved.apply(d.staged.get(j));
        }
        invariant(saved.size() == d.text.size(), "working-line-count", n->name);
        int pos = 0;
        Array<Line *> replayed = saved.lines();
        for (int k = 0; k < replayed.size(); ++k) {
            Line *l = replayed[k];
            Line *actual = d.text.select(++pos);
            invariant(actual && actual->id == l->id && actual->author == l->author &&
                          actual->text == l->text,
                      "working-replay", n->name);
        }
    }
    history.check(heads);
    Array<IndexHit> hits = index.scan("", true);
    for (int h = 0; h < hits.size(); ++h) {
        const Array<Posting> &list = *hits[h].list;
        for (int i = 0; i < list.size(); ++i) {
            string posting = keyFor(list[i].file, list[i].line, hits[h].key);
            invariant(expectedPostings.find(posting) != nullptr, "unexpected-posting", posting);
            expectedPostings.erase(posting);
        }
    }
    invariant(!expectedPostings.size(), "missing-postings", num(expectedPostings.size()));
    for (int i = 0; i < 50; ++i) {
        string name = slots[i] ? slots[i]->name : num(i);
        compareEdges(links.out[i], rebuiltLinks.out[i], name);
        compareEdges(links.in[i], rebuiltLinks.in[i], name);
        compareEdges(embeds.out[i], rebuiltEmbeds.out[i], name);
        compareEdges(embeds.in[i], rebuiltEmbeds.in[i], name);
        for (int j = 0; j < embeds.out[i].size(); ++j) {
            invariant(!embeds.path(embeds.out[i][j].slot, i).size(), "embed-cycle", name);
        }
    }
}
