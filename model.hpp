#ifndef PAPERTRAIL_MODEL_HPP
#define PAPERTRAIL_MODEL_HPP
#include "text.hpp"
#include "filters.hpp"
#include "index.hpp"
struct Commit{
    // Distinguish the permanent commit ID and clock tick from temporary ancestor-search stamps.
    ID id=0,tick=0,stampA=0,stampB=0;
    // Depth measures ancestry; references count incoming child and document-head pointers.
    int depth=0,refs=0;
    Commit* parent[2]={}; // The second parent slot is part of the DAG representation.
    // A saved commit owns its queue and traversal reads it by index.
    Ring<Op> ops;
    // The head filter includes bits inherited from earlier versions.
    Filter bloom;
};
inline void replay(Commit* c,Text& result){
    // Stack the history because parent pointers run backwards in time.
    Stack<Commit*> history;
    // Walk through first parents until the root commit.
    for(;c;c=c->parent[0])history.push(c);
    while(history.size()){
        c=history.pop(); // The oldest unseen commit is now on top.
        // Replay a commit's operations in their original FIFO order.
        for(int i=0;i<c->ops.size();++i)result.apply(c->ops.get(i));
    }
}
struct Common{
    // Null signals that separate root histories never meet.
    Commit* best=nullptr;
    // Keep the commits unique to each head to produce the ahead report.
    Array<Commit*> only[2];
};
class History{
    // Registry of commits still owned by a head or child.
    Map<ID,Commit*> byID;
    // Separate counters provide permanent identities and temporary traversal tags.
    ID nextID=1,stamp=0;
    static void mark(Commit* head,ID tag,bool second,Array<Commit*>& reached){
        // Store the pending ancestor traversal explicitly.
        Stack<Commit*> todo;
        // Begin at the document's current head.
        todo.push(head);
        while(todo.size()){
            // Remove one pending ancestor to process it.
            Commit* c=todo.pop();
            // Select the stamp corresponding to the starting head.
            ID& seen=second?c->stampB:c->stampA;
            // A previously visited ancestor needs no second visit.
            if(seen==tag)continue;
            // Mark before exploring parents to prevent repeated work.
            seen=tag;
            // Retain this reachable commit for the later intersection scan.
            reached.push(c);
            // Push existing parents so the first parent is visited first.
            for(int i=1;i>=0;--i)if(c->parent[i])todo.push(c->parent[i]);
        }
    }
public:
    Commit* make(Commit* parent,ID tick,Ring<Op>* staged=nullptr){
        // Allocate a commit with an empty operation queue.
        Commit* c=new Commit;
        // Give it the next permanent commit number.
        c->id=nextID++;
        // Store the tick of the creation or save command.
        c->tick=tick;
        c->refs=1; // The caller transfers its document head to this new commit.
        if(parent){
            // Link the new version to the prior document head.
            c->parent[0]=parent;
            // One parent edge adds one level to history depth.
            c->depth=parent->depth+1;
            // Preserve earlier positive bits, including stale positives after deletions.
            c->bloom=parent->bloom;
            ++parent->refs; // The new child now holds a reference of its own.
        }
        if(staged){
            // Move staged operations into the commit in constant time.
            c->ops.swap(*staged);
            // Insert tokens introduced by inserts or by replacement text into the inherited filter.
            for(int i=0;i<c->ops.size();++i)tokens(c->ops.get(i).newText,[&](const string& t){c->bloom.probe(t,1);});
        }
        // Register the commit so references and invariants can find it by ID.
        byID.put(c->id,c);
        return c;
    }
    void release(Commit* c){
        // Use an explicit stack to avoid recursive cleanup of a long history.
        Stack<Commit*> pending;
        // A null head has no reference to release.
        if(c)pending.push(c);
        while(pending.size()){
            // Process one lost reference at a time.
            c=pending.pop();
            if(--c->refs)continue; // Another head or child still needs this history.
            // Releasing a dead child also releases one reference to each of its parents.
            for(Commit* p:c->parent)if(p)pending.push(p);
            // Remove the ID entry before making the pointer invalid.
            byID.erase(c->id);
            // Destroy the filter and operation queue together with the commit.
            delete c;
        }
    }
    Common common(Commit* a,Commit* b){
        Common result;
        // Retain only commits reached from the two input heads.
        Array<Commit*> reached[2];
        // Start a new traversal without clearing every commit in the registry.
        ++stamp;
        // Mark all ancestors of the first document.
        mark(a,stamp,false,reached[0]);
        // Independently mark all ancestors of the second document.
        mark(b,stamp,true,reached[1]);
        // Compare only the reachable commits to keep cost proportional to the visited history.
        for(int side=0;side<2;++side)for(int j=0;j<reached[side].size();++j){
            Commit* c=reached[side][j];
            // A commit lacking one traversal stamp is ahead on one side.
            if(c->stampA!=stamp||c->stampB!=stamp)result.only[side].push(c);
            // Prefer the deepest common ancestor encountered so far.
            else if(!result.best||c->depth>result.best->depth||
                    // Equal depths use the lower numeric CommitID.
                    (c->depth==result.best->depth&&c->id<result.best->id))result.best=c;
        }
        return result;
    }
    void check(Map<ID,int>& expected)const{
        // Traverse all currently registered commits to reconstruct child references.
        byID.each([&](ID,Commit* c){
            // Use minus one so a root with no parents expects depth zero.
            int depth=-1;
            for(Commit* p:c->parent)if(p){
                // Parent IDs must precede the child, which also proves the graph cannot cycle.
                invariant(byID.find(p->id)&&*byID.find(p->id)==p&&p->id<c->id,"dag-parent","c"+num(c->id));
                // Read how many references have already been attributed to the parent.
                int* refs=expected.find(p->id);
                // Count this child's edge in addition to any document-head references.
                expected.put(p->id,refs?*refs+1:1);
                // Keep the largest observed parent depth.
                if(p->depth>depth)depth=p->depth;
            }
            // Check the stored depth against the independent parent calculation.
            invariant(c->depth==depth+1,"dag-depth","c"+num(c->id));
        });
        expected.each([&](ID id,int refs){
            // Resolve every expected reference by its registered ID.
            auto p=byID.find(id);
            // Compare the reconstructed count with the count used for actual reclamation.
            invariant(p&&(*p)->refs==refs,"dag-refcount","c"+num(id));
        });
        // Detect an unreferenced commit that is still present in the registry.
        invariant(expected.size()==byID.size(),"dag-reachability","commit registry");
    }
};
// Preserve a target's spelling, reference type and repeated-occurrence count.
struct Ref{string target;bool embed=false;int count=0;};
using Refs=Array<Ref>;
inline bool targetName(const string& s){
    // An empty target cannot name a document.
    if(s.empty())return false;
    // A relative target must be a single name in the source document's folder.
    if(s[0]!='/')return validName(s)&&s!=".."&&s!=".";
    for(string::size_type pos=1;;){
        // Split an absolute target at the next path separator.
        auto slash=s.find('/',pos);
        // Isolate one path component without its slashes.
        string part=s.substr(pos,slash==string::npos?slash:slash-pos);
        // Reject malformed components or relative-navigation tokens inside an absolute reference.
        if(!validName(part)||part=="."||part=="..")return false;
        // The final valid component completes the absolute target.
        if(slash==string::npos)return true;
        // Otherwise validate the next component.
        pos=slash+1;
    }
}
template<class F> void markup(const string& text,F visit){
    for(string::size_type i=0;i<text.size();++i){
        // Distinguish an embed opening delimiter from ordinary link markup.
        bool embed=text.compare(i,8,"{{embed:")==0;
        // Skip ordinary text one byte at a time.
        if(!embed&&text.compare(i,2,"[[")!=0)continue;
        // Skip the correct number of opening delimiter characters.
        auto begin=i+(embed?8:2);
        // Search for the closing delimiter of the same kind.
        auto end=text.find(embed?"}}":"]]",begin);
        // Leave an unfinished opening as plain text.
        if(end==string::npos)continue;
        // Extract the candidate path without the markup characters.
        string target=text.substr(begin,end-begin);
        // A malformed target is also ordinary text.
        if(!targetName(target))continue;
        // Deliver the validated target and reference kind to the caller.
        visit(target,embed);
        i=end+1; // The loop increment advances beyond the closing pair.
    }
}
inline int refIndex(const Refs& refs,const string& target,bool embed){
    // Match both spelling and type because the two graphs are independent.
    for(int i=0;i<refs.size();++i)if(refs[i].target==target&&refs[i].embed==embed)return i;
    return -1;
}
inline void alter(Refs& refs,const string& target,bool embed,int delta){
    // Locate the accumulated count for this spelling and reference kind.
    int i=refIndex(refs,target,embed);
    // Record the first occurrence in encounter order.
    if(i<0){refs.push({target,embed,delta});return;}
    // Increase or decrease the existing multiplicity.
    refs[i].count+=delta;
    // A net count of zero removes the reference altogether.
    if(!refs[i].count)refs.erase(i);
}
inline Refs referenceDelta(const Op& op){
    // Accumulate an edit's net changes before touching the saved references.
    Refs delta;
    // Subtract each occurrence in the old version.
    markup(op.oldText,[&](const string& s,bool e){alter(delta,s,e,-1);});
    // Add each occurrence in the replacement version.
    markup(op.newText,[&](const string& s,bool e){alter(delta,s,e,1);});
    return delta; // References present equally often in both versions have cancelled out.
}
struct Doc{
    // A permanent FileID identifies this document; modified records its latest save tick.
    ID file=0,modified=0;
    // Use a compact slot for the bounded graphs, independently of the growing FileID.
    int slot=-1;
    // Starring changes how the explorer groups a file.
    bool starred=false;
    // Store the immediately visible working lines in the AVL tree.
    Text text;
    // Keep edits here until save or discard.
    Ring<Op> staged;
    // The head points to the latest saved version, even while edits are staged.
    Commit* head=nullptr;
    Refs refs; // Saved spellings survive even when a target disappears.
    Refs missing; // Unresolved links and embeds, including their multiplicities.
};
struct Entry{
    // Cache the absolute path alongside the local display name.
    string name,path;
    // Navigate upwards or find the containing folder through this pointer.
    Entry* parent=nullptr;
    // Keep child entries in their original creation order.
    Array<Entry*> children;
    Doc* doc=nullptr; // A folder has children; a file owns a Doc.
    // Remember original creation order across bin and restore operations.
    ID order=0;
    // Binned nodes remain allocated but are hidden from live lookup.
    bool live=true;
    // Only a file owns a document payload; deleting a null folder payload is harmless.
    ~Entry(){delete doc;}
};
// Store the original parent identity and printable path for restore fallback.
struct BinItem{ID id;Entry* node;Entry* original;string from;};
// Join components with exactly one slash at the root boundary.
inline string joined(const string& parent,const string& name){return parent=="/"?"/"+name:parent+"/"+name;}
// An adjacency entry counts all references to the same destination slot.
struct Edge{int slot=0,count=0;};
using Edges=Array<Edge>;
inline int edgeIndex(const Edges& edges,int slot){
    // Return the position of the matching neighbour in its creation-order list.
    for(int i=0;i<edges.size();++i)if(edges[i].slot==slot)return i;
    return -1;
}
inline void setEdge(Edges& edges,int slot,int count){
    // Find the existing edge before deciding whether to update its count or create it.
    int i=edgeIndex(edges,slot);
    // Append the newly created edge after all existing neighbours.
    if(i<0){if(count)edges.push({slot,count});}
    // Remove a neighbour once its last reference disappears.
    else if(!count)edges.erase(i);
    // An existing nonzero edge keeps its original position.
    else edges[i].count=count;
}
struct Graph{
    Edges out[50],in[50]; // Slot numbers are recycled only after a permanent deletion.
    // Make the outgoing edge and its reverse entry agree at the same time.
    void set(int a,int b,int count){setEdge(out[a],b,count);setEdge(in[b],a,count);}
    Array<int> path(int start,int goal)const{
        // Remember which outgoing edge a suspended DFS vertex should examine next.
        struct Frame{int at,next;};
        // Store DFS frames explicitly instead of relying on recursion.
        Stack<Frame> stack;
        // Record one predecessor per visited vertex to reconstruct a diagnostic route.
        int parent[50];
        for(int& p:parent)p=-2; // -2 means unseen, -1 marks the DFS root.
        // The start has no predecessor.
        parent[start]=-1;
        // Start DFS at the proposed embed target.
        stack.push({start,0});
        while(stack.size()){
            // Resume the most recently suspended traversal frame.
            Frame f=stack.pop();
            // Reaching the source proves that the proposed edge closes a cycle.
            if(f.at==goal){
                Stack<int> reverse;
                // Follow predecessor links from destination back to the DFS start.
                for(int p=goal;p!=-1;p=parent[p])reverse.push(p);
                Array<int> route;
                // Reverse the chain to print it in traversal order.
                while(reverse.size())route.push(reverse.pop());
                return route;
            }
            // Backtrack when all neighbours have been examined.
            if(f.next==out[f.at].size())continue;
            // Select one neighbouring vertex and advance the saved edge cursor.
            int child=out[f.at][f.next++].slot;
            stack.push(f); // Resume this vertex after the child finishes.
            // Give each newly discovered vertex one predecessor and start at its first edge.
            if(parent[child]==-2){parent[child]=f.at;stack.push({child,0});}
        }
        // No path exists between the proposed target and source.
        return {};
    }
};
inline void indexOp(Index& index,ID file,const Op& op){
    // Two flags per distinct token encode membership in the old and new line.
    Map<string,int> flags;
    // Mark every old token, collapsing repeated words on the same line.
    tokens(op.oldText,[&](const string& key){flags.put(key,1);});
    tokens(op.newText,[&](const string& key){
        // Read the old membership bits if this token has appeared already.
        int* bits=flags.find(key);
        // Add the new-text bit without clearing the old-text bit.
        flags.put(key,(bits?*bits:0)|2);
    });
    // Decide one index change per distinct token.
    flags.each([&](const string& key,int bits){
        if(bits!=3)index.update(key,{file,op.id},bits==2); // Common words retain their posting.
    });
}
#endif
