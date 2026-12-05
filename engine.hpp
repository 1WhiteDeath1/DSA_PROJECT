#ifndef PAPERTRAIL_ENGINE_HPP
#define PAPERTRAIL_ENGINE_HPP
#include "model.hpp"
// Keep parsed argument text and whether the user surrounded it with quotes.
struct Arg{string value;bool quoted=false;};
class Engine{
    // Route all command output through one stream, including isolated fuzz output.
    std::ostream& out;
    // Own the live directory root and the separate root for recycled items.
    Entry root,trash;
    // Track the working folder used for relative commands.
    Entry* folder=&root;
    // Keep an optional open editor independently of the working directory.
    Entry* opened=nullptr;
    // Map compact graph positions to documents without reusing permanent FileIDs.
    Entry* slots[50]={};
    // For two different files, ordinary saves cannot change their last shared commit.
    Commit* forkPoint[50][50]={};
    Array<Entry*> files; // Increasing FileID order; includes detached documents.
    // Preserve detached entries and their original parent identities.
    Array<BinItem> bin;
    // Resolve live absolute paths to nodes through a handwritten hash map.
    Map<string,Entry*> paths;
    // Resolve permanent FileIDs from search postings.
    Map<ID,Entry*> byFile;
    // Own the registry and reference counting of immutable commits.
    History history;
    // Share one inverted B+ tree among all documents.
    Index index;
    // Keep ordinary links separate from display-expanding embeds.
    Graph links,embeds;
    // Own the exact blocked words, counters and lookup statistics.
    Blocklist blocklist;
    // Keep all monotonic IDs and the deterministic command clock in this engine.
    ID tick=0,nextFile=1,nextLine=1,nextBin=1,nextOrder=1,checks=0;
    // Track whether command checking is active and whether execution should finish.
    bool checking=false,stopping=false;
    // Remember nested script filenames while they are executing.
    Array<string> scripts;
    // Read logical time in one place so results do not depend on a wall clock.
    ID now()const{return tick;}
    // Resolve absolute paths and navigation relative to the current folder.
    Entry* resolve(const string& path)const;
    // Require a resolved explorer entry to contain a document.
    Entry* document(const string& name)const;
    // Refuse editor operations when no document is open.
    Entry* current()const;
    // Resolve markup relative to its owning document.
    Entry* target(Entry* source,const string& name)const;
    // Produce a short same-folder name or an absolute cross-folder path.
    string label(Entry* node)const;
    // Format the path that explains an embed-cycle refusal.
    string cycleText(const Array<int>& path)const;
    // Reconcile one source's saved references with its outgoing and reverse edges.
    void sync(Entry* source,const Refs& refs,Graph& link,Graph& embed)const;
    // Heal or break references when live names change.
    void syncAll();
    // Check newly introduced embed edges before publishing candidate changes.
    void checkNewCycles(const Graph& graph,const Graph& old,const string& reason)const;
    // Insert into a parent's child array in creation order.
    void attach(Entry* parent,Entry* node);
    // Unlink a subtree without destroying it.
    void detach(Entry* node);
    // Add or remove live path-table entries recursively.
    void publish(Entry* node,bool live);
    // Release a subtree and, when required, purge its global registrations.
    void destroy(Entry* node,bool purge);
    // Create a folder, independent document or shared-history fork.
    void create(const string& name,bool isFolder,Entry* source=nullptr);
    // Move a complete subtree into the recycle bin.
    void remove(Entry* n);
    // Restore an item by its persistent bin number.
    void restore(ID item);
    // Permanently free every detached subtree.
    void emptyBin();
    // Sort and print the current folder according to the requested criteria.
    void list(const string& key,bool descending);
    // Report metadata for a file.
    void properties(Entry* n);
    // Translate an author's one-based edit command into a reversible ID-based operation.
    void edit(const string& author,const string& verb,const string& position,const string& text);
    // Publish the staged queue as a new saved version.
    void save();
    // Undo the staging queue without changing the current commit.
    void discard();
    // Expand working embeds while respecting the active path and depth limit.
    void display(Entry* n,int depth,bool active[50],int& blocked);
    // Count authors in first-appearance order.
    void authors();
    // Print the open document's first-parent history.
    void log();
    // Reconstruct a saved revision without changing the editor.
    void view(const string& id);
    // Report shared ancestry and branch-specific commits.
    void common(Entry* a,Entry* b);
    // Find exact or prefix postings and translate them into current line numbers.
    void search(string term);
    // Traverse outgoing links in breadth-first distance order.
    void related(int hops);
    // Compare working documents using shingles, Bloom estimates and exact containment.
    void similar(int k,int threshold);
    // Independently verify trees, references, graphs, postings and filters.
    void check();
    // Run a reproducible command workload in an isolated engine.
    void fuzz(ID seed,int commands);
    // Validate a parsed command against its public contract and execute it.
    void dispatch(const Array<Arg>& args);
    // Finish a checking interval and report its command count.
    void summary();
    // Select one valid next command from the seeded generator and existing state.
    string generated(Word& state,int step);
public:
    // Construct an engine attached to a chosen output stream.
    explicit Engine(std::ostream& stream);
    // Destroy live and recycled documents, releasing their shared histories.
    ~Engine();
    // Let the input loop see when exit has been requested.
    bool done()const{return stopping;}
    // Construct the bounded-width breadcrumb followed by the input prompt.
    string prompt()const;
    // Handle one physical command line from either source.
    void execute(const string& line,bool echo);
    // Execute a filename against the existing in-memory state.
    void script(const string& filename);
    // Close an active checker interval and stop execution.
    void finish();
};
#endif
