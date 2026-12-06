#ifndef PAPERTRAIL_ENGINE_HPP
#define PAPERTRAIL_ENGINE_HPP
#include "model.hpp"

struct Arg {
    string value;
    bool quoted = false;
};

class Engine {
    ostream &out;
    Entry root, trash;
    Entry *folder = &root;
    Entry *opened = nullptr;
    Entry *slots[50] = {};
    Commit *forkPoint[50][50] = {};
    Array<Entry *> files;
    Array<BinItem> bin;
    Map<string, Entry *> paths;
    Map<ID, Entry *> byFile;
    History history;
    Index index;
    Graph links, embeds;
    Blocklist blocklist;
    ID tick = 0, nextFile = 1, nextLine = 1, nextBin = 1, nextOrder = 1, checks = 0;
    bool checking = false, stopping = false;
    Array<string> scripts;

    ID now() const {
        return tick;
    }

    Entry *resolve(const string &path) const;
    Entry *document(const string &name) const;
    Entry *current() const;
    Entry *target(Entry *source, const string &name) const;
    string label(Entry *node) const;
    string cycleText(const Array<int> &path) const;
    void sync(Entry *source, const Refs &refs, Graph &link, Graph &embed) const;
    void syncAll();
    void checkNewCycles(const Graph &graph, const Graph &old, const string &reason) const;
    void attach(Entry *parent, Entry *node);
    void detach(Entry *node);
    void publish(Entry *node, bool live);
    void destroy(Entry *node, bool purge);
    void create(const string &name, bool isFolder, Entry *source = nullptr);
    void remove(Entry *n);
    void restore(ID item);
    void emptyBin();
    void list(const string &key, bool descending);
    void properties(Entry *n);
    void edit(const string &author, const string &verb, const string &position, const string &text);
    void save();
    void discard();
    void display(Entry *n, int depth, bool active[50], int &blocked);
    void authors();
    void log();
    void view(const string &id);
    void common(Entry *a, Entry *b);
    void search(string term);
    void related(int hops);
    void similar(int k, int threshold);
    void check();
    void fuzz(ID seed, int commands);
    void handleEdit(const Array<Arg> &args);
    void dispatch(const Array<Arg> &args);
    void summary();
    string generated(Word &state, int step);

public:
    explicit Engine(ostream &stream);
    ~Engine();

    bool done() const {
        return stopping;
    }

    string prompt() const;
    void execute(const string &line, bool echo);
    void script(const string &filename);
    void finish();
};
#endif
