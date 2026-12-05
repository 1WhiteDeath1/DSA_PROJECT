#include "engine.hpp"
Engine::Engine(std::ostream& stream):out(stream){
    // Give the top breadcrumb its literal display name.
    root.name="root";
    // Use slash as the canonical absolute path of the root folder.
    root.path="/";
    // The bin has its own tree root to own detached subtrees.
    trash.name="Recycle Bin";
    // Keep this hidden root outside normal navigation.
    trash.live=false;
    // Make root lookup work through the same path table as every other node.
    paths.put("/",&root);
}
Engine::~Engine(){
    // Destroy every live subtree while the shared history still exists.
    for(int i=0;i<root.children.size();++i)destroy(root.children[i],false);
    // Also destroy detached items, which no live folder owns.
    for(int i=0;i<trash.children.size();++i)destroy(trash.children[i],false);
}
Entry* Engine::resolve(const string& path)const{
    // Form the canonical lookup key when the path is already simple.
    string absolute=path.empty()?"":(path[0]=='/'?path:joined(folder->path,path));
    // Try the direct hash lookup before walking individual path segments.
    auto hit=paths.find(absolute);
    if(hit)return *hit; // Ordinary open and absolute link lookup need one hash lookup.
    // Relative navigation starts in the current folder, absolute navigation at root.
    Entry* cursor=!path.empty()&&path[0]=='/'?const_cast<Entry*>(&root):folder;
    for(string::size_type p=0;p<path.size();){
        // Locate the end of this path component.
        auto end=path.find('/',p);
        // Extract the component without its surrounding slashes.
        string part=path.substr(p,end==string::npos?end:end-p);
        // Empty components and a single dot leave the folder unchanged.
        if(!part.empty()&&part!="."){
            // Files cannot contain any further path components.
            if(cursor->doc)return nullptr;
            // Move up one directory while preventing movement above root.
            if(part==".."){require(cursor!=&root,"already at the root");cursor=cursor->parent;}
            else{
                // Resolve the child of the current traversal position.
                auto child=paths.find(joined(cursor->path,part));
                // Stop when the requested path does not exist.
                if(!child)return nullptr;
                // Continue relative to the child just found.
                cursor=*child;
            }
        }
        // Stop after the last path component.
        if(end==string::npos)break;
        // Advance past the slash to inspect the next component.
        p=end+1;
    }
    // Return the destination or reject an empty path.
    return path.empty()?nullptr:cursor;
}
Entry* Engine::document(const string& name)const{
    // Resolve a name before checking whether it is suitable for a file command.
    Entry* n=resolve(name);
    // Report a missing path with the original argument spelling.
    require(n!=nullptr,name+" does not exist");
    // A folder cannot be opened or used as a document.
    require(n->doc!=nullptr,name+" is a folder, not a document");
    return n;
}
// Require an open file before running an editor or per-document graph command.
Entry* Engine::current()const{require(opened!=nullptr,"no document is open");return opened;}
Entry* Engine::target(Entry* source,const string& name)const{
    // Interpret relative markup using the source file's containing folder.
    string key=name[0]=='/'?name:joined(source->parent->path,name);
    // Use the live path table to resolve the target in expected constant table time.
    auto p=paths.find(key);
    // Both a missing entry and a folder are unresolved document targets.
    return p&&(*p)->doc?*p:nullptr;
}
// Use a short local name for neighbours in the same folder.
string Engine::label(Entry* n)const{return n->parent==(opened?opened->parent:folder)?n->name:n->path;}
string Engine::prompt()const{
    // Stack path components because parent links run from the leaf to the root.
    Stack<string> reversed;
    // Collect folder names while climbing towards the root.
    for(Entry* p=folder;p!=&root;p=p->parent)reversed.push(p->name);
    Array<string> parts;
    // Reverse the collected names into display order.
    while(reversed.size())parts.push(reversed.pop());
    // Add the open document as the final breadcrumb, if one exists.
    if(opened)parts.push(opened->name);
    // Always begin the unabridged breadcrumb at root.
    string full="root";
    // Separate the components using the required prompt delimiter.
    for(int i=0;i<parts.size();++i)full+=" > "+parts[i];
    // Use the full breadcrumb if its width is at most forty.
    if(full.size()<=40)return full+" $ ";
    // Preserve the last component even if it alone exceeds the display budget.
    string tail=parts[parts.size()-1];
    for(int i=parts.size()-2;i>=0;--i){
        // Try including one more preceding component.
        string candidate=parts[i]+" > "+tail;
        // Count the thirteen characters in the root-and-ellipsis prefix.
        if(13+candidate.size()>40)break;
        // Keep this longer suffix only when it still fits.
        tail=candidate;
    }
    // Finish the shortened breadcrumb with the shell prompt.
    return "root > ... > "+tail+" $ ";
}
void Engine::attach(Entry* parent,Entry* n){
    // Make upward navigation point to the receiving folder.
    n->parent=parent;
    int i=0;
    // Find the entry's original-order position among its new siblings.
    while(i<parent->children.size()&&parent->children[i]->order<n->order)++i;
    parent->children.insert(i,n); // A restore recovers the original creation-order tie.
}
void Engine::detach(Entry* n){
    // Work with the owning parent's child array.
    auto& children=n->parent->children;
    // Remove only the pointer; the caller will reattach or destroy the actual entry.
    for(int i=0;i<children.size();++i)if(children[i]==n){children.erase(i);break;}
}
void Engine::publish(Entry* n,bool live){
    // Update the visibility flag for both folders and files.
    n->live=live;
    // Recompute a restored path before publishing it in the hash table.
    if(live){n->path=joined(n->parent->path,n->name);paths.put(n->path,n);}
    // Remove the old path when hiding an entry in the bin.
    else paths.erase(n->path);
    // Apply visibility and path changes to every descendant.
    for(int i=0;i<n->children.size();++i)publish(n->children[i],live);
}
void Engine::destroy(Entry* n,bool purge){
    // Free descendants before destroying the folder that owns them.
    for(int i=0;i<n->children.size();++i)destroy(n->children[i],purge);
    if(n->doc){
        Doc& d=*n->doc;
        // A permanent user deletion must also remove references from live registries.
        if(purge){
            // Remove this file's postings by scanning the linked index leaves.
            index.purge(d.file);
            // Stop resolving its FileID after permanent deletion.
            byFile.erase(d.file);
            // Remove it from FileID-order iteration and from the fifty-document count.
            for(int i=0;i<files.size();++i)if(files[i]==n){files.erase(i);break;}
        }
        // Return the bounded graph slot for reuse by a future FileID.
        slots[d.slot]=nullptr;
        // Discard non-owning ancestry entries before this file's head can be freed.
        for(int i=0;i<50;++i){forkPoint[i][d.slot]=nullptr;forkPoint[d.slot][i]=nullptr;}
        // Drop this document's ownership of its head and cascade if necessary.
        history.release(d.head);
    }
    // Release the entry and its document payload after unlinking external owners.
    delete n;
}
void Engine::sync(Entry* source,const Refs& refs,Graph& link,Graph& embed)const{
    // Accumulate resolved counts separately for link and embed targets.
    int totals[2][50]={};
    // Read the compact source index shared by both graphs.
    int slot=source->doc->slot;
    // Only visible source documents may contribute live edges.
    if(source->live)for(int i=0;i<refs.size();++i){
        // Resolve each stored spelling against today's live path table.
        Entry* dest=target(source,refs[i].target);
        // Multiple spellings can refer to the same target; sum their multiplicities.
        if(dest)totals[refs[i].embed][dest->doc->slot]+=refs[i].count;
    }
    for(int type=0;type<2;++type){
        // Select the appropriate adjacency structure for this pass.
        Graph& graph=type?embed:link;
        // Read this source's current outgoing neighbour order.
        auto& outgoing=graph.out[slot];
        // Iterate backwards so removing a neighbour cannot skip the following one.
        for(int i=outgoing.size()-1;i>=0;--i){
            // Obtain the destination whose count needs reconciliation.
            int dest=outgoing[i].slot;
            graph.set(slot,dest,totals[type][dest]); // Existing edges retain insertion order.
        }
    }
    // Make a second pass to append newly resolved edges in encounter order.
    if(source->live)for(int i=0;i<refs.size();++i){
        // Resolve aliases relative to this source document.
        Entry* dest=target(source,refs[i].target);
        if(dest){
            int d=dest->doc->slot;
            // Store both outgoing and incoming counts using the same total.
            (refs[i].embed?embed:link).set(slot,d,totals[refs[i].embed][d]);
        }
    }
}
void Engine::syncAll(){
    // Re-resolve saved names when a file appears, disappears or changes path.
    for(int i=0;i<files.size();++i){
        Entry* source=files[i];
        Doc& d=*source->doc;
        sync(source,d.refs,links,embeds); // Repair outgoing and incoming adjacency.
        Refs missing;
        if(source->live)for(int j=0;j<d.refs.size();++j){
            const Ref& ref=d.refs[j];
            if(!target(source,ref.target))missing.push(ref); // Keep only still-unresolved spellings.
        }
        d.missing.swap(missing); // Binned sources expose no broken references.
    }
}
string Engine::cycleText(const Array<int>& route)const{
    // Begin the diagnostic on a new line with the required two spaces.
    string text="\n  ";
    // Print the DFS route from proposed destination back to source.
    for(int i=0;i<route.size();++i)text+=label(slots[route[i]])+" -> ";
    // Close the cycle by repeating its first vertex.
    return text+label(slots[route[0]]);
}
void Engine::checkNewCycles(const Graph& graph,const Graph& old,const string& reason)const{
    // Inspect each candidate edge whose presence might have changed.
    for(int a=0;a<50;++a)for(int i=0;i<graph.out[a].size();++i){
        int b=graph.out[a][i].slot;
        // An already present edge alone cannot create a new cycle.
        if(edgeIndex(old.out[a],b)>=0)continue;
        // Check if the new destination can already reach its proposed source.
        Array<int> route=graph.path(b,a);
        // A nonempty return path closes a cycle and rejects this command.
        if(route.size())throw reason+cycleText(route);
    }
}
void Engine::create(const string& name,bool isFolder,Entry* source){
    // A branch is created in its source file's folder.
    Entry* parent=source?source->parent:folder;
    // Validate the name and reserve the two navigation components.
    require(validName(name)&&name!="."&&name!="..","invalid name \""+name+"\"");
    // Refuse a collision before changing the explorer or consuming IDs.
    require(!paths.find(joined(parent->path,name)),name+" already exists in "+parent->path);
    // The count includes files owned by the bin and every fork.
    if(!isFolder)require(files.size()<50,"limit of 50 documents reached");
    // Branch only from a saved source so its head fully describes the copy.
    if(source)require(!source->doc->staged.size(),source->name+" has staged changes; save or discard first");
    // Allocate an explorer entry for the new folder or file.
    Entry* n=new Entry;
    // Set its name and remember its tentative creation-order number.
    n->name=name;n->order=nextOrder;
    // Install the parent and child pointers.
    attach(parent,n);
    // Make the new absolute path resolvable.
    publish(n,true);
    // A folder needs no FileID, commit or graph slot.
    if(isFolder){++nextOrder;return;}
    // Give the file its own document state and editable tree.
    n->doc=new Doc;
    Doc& d=*n->doc;
    // Use the next unused global FileID.
    d.file=nextFile;
    // Creation is the latest modification until the first successful save.
    d.modified=now();
    // Assign any free graph slot while retaining the file's distinct permanent ID.
    for(int i=0;i<50;++i)if(!slots[i]){slots[i]=n;d.slot=i;break;}
    // Append in creation order, which is also ascending FileID order.
    files.push(n);
    // Support constant-time lookups of postings by file number.
    byFile.put(d.file,n);
    if(source){
        // Copy saved reference spellings so the fork resolves in its own context.
        d.refs=source->doc->refs;
        // Point the branch at the exact same immutable saved version.
        d.head=source->doc->head;
        // Its new head is an additional owner of that commit.
        ++d.head->refs;
        // Give the branch independent line nodes while preserving IDs, text and authors.
        source->doc->text.each([&](Line* l){d.text.insert(d.text.size()+1,l->id,l->text,l->author);});
    }
    // Keep the old adjacency lists for rollback if name healing closes a cycle.
    Graph oldLink=links,oldEmbed=embeds;
    syncAll(); // New names may heal links or embeds in older documents.
    // Check whether making this new name available introduced a cycle.
    try{checkNewCycles(embeds,oldEmbed,"creation rejected, it would create an embed cycle");}
    catch(const string&){
        // Restore the previous adjacency lists on refusal.
        links=oldLink;embeds=oldEmbed;
        // Unpublish and free the tentative file and release its shared-head reference.
        detach(n);publish(n,false);destroy(n,true);
        syncAll(); // Restore unresolved names that briefly pointed to the rejected file.
        // Propagate the original cycle diagnostic to the command loop.
        throw;
    }
    if(source){
        // Add this fork's own FileID to postings while retaining the source's LineIDs.
        d.text.each([&](Line* l){tokens(l->text,[&](const string& t){index.update(t,{d.file,l->id},true);});});
        // The fork inherits its source's relationship to every other document.
        for(int i=0;i<50;++i)if(slots[i]&&i!=d.slot){
            Commit* ancestor=i==source->doc->slot?d.head:forkPoint[source->doc->slot][i];
            forkPoint[d.slot][i]=ancestor;
            forkPoint[i][d.slot]=ancestor;
        }
    // An independent file starts with a new empty root commit.
    }else d.head=history.make(nullptr,now());
    // Consume IDs and creation order only after validation succeeds.
    ++nextOrder;++nextFile;
    // Print the new file's stable identifier.
    out<<"created "<<name<<" (F"<<d.file<<")";
    // A fork additionally reports its source and shared commit.
    if(source)out<<" as a fork of "<<source->name<<" at c"<<d.head->id;
    out<<"\n";
}
static bool inside(Entry* n,Entry* ancestor){
    // Follow parent pointers to test membership in a subtree.
    for(;n;n=n->parent)if(n==ancestor)return true;
    return false;
}
void Engine::remove(Entry* n){
    // Keep the active working directory attached to the live tree.
    require(n!=&root&&!inside(folder,n),"cannot remove the current folder or its ancestor");
    // Check every document contained in the requested subtree.
    for(int i=0;i<files.size();++i)if(inside(files[i],n))
        // Refuse the entire removal if even one descendant has unsaved changes.
        require(!files[i]->doc->staged.size(),files[i]->name+" has staged changes; save or discard first");
    // Remember the original folder and path before detaching.
    bin.push({nextBin,n,n->parent,n->parent->path});
    // Close the editor if its file is about to become invisible.
    if(opened&&inside(opened,n))opened=nullptr;
    // Remove paths, unlink from the old parent and transfer ownership to the bin.
    publish(n,false);detach(n);attach(&trash,n);
    // Turn neighbours' references to the hidden files back into unresolved names.
    syncAll();
    // Assign the next permanent bin number and print the move confirmation.
    out<<"moved "<<n->name<<(n->doc?"":"/")<<" to the recycle bin as item "<<nextBin++<<"\n";
}
void Engine::restore(ID id){
    int i=0;
    // Find the displayed bin number, which is independent of its array index.
    while(i<bin.size()&&bin[i].id!=id)++i;
    // A missing bin number leaves all entries in place.
    require(i<bin.size(),"the bin has no item "+num(id));
    // Keep a local copy before the eventual removal from the bin array.
    BinItem item=bin[i];
    Entry* n=item.node;
    // Restore to the original folder if live, or to the live root otherwise.
    Entry* parent=item.original->live?item.original:&root;
    // Remember the original name for the diagnostic and possible rollback.
    string old=n->name;
    // Separate the final extension so the restore suffix goes before it.
    string suffix=ext(old),base=old.substr(0,old.size()-suffix.size());
    // Add as many suffixes as needed to obtain a free path.
    while(paths.find(joined(parent->path,base+suffix)))base+="_restored";
    n->name=base+suffix;
    // Move the detached subtree back to its destination and recompute live paths.
    detach(n);attach(parent,n);publish(n,true);
    // Preserve graph state while attempting to heal newly resolvable references.
    Graph oldLink=links,oldEmbed=embeds;
    // Reconnect incoming and outgoing edges using the restored names.
    syncAll();
    // Reject a restoration that would create a cycle through healed embeds.
    try{checkNewCycles(embeds,oldEmbed,"restore rejected, it would create an embed cycle");}
    catch(const string&){
        // Undo tentative graph changes on that refusal.
        links=oldLink;embeds=oldEmbed;
        // Return the subtree to the bin with its original name.
        publish(n,false);detach(n);attach(&trash,n);n->name=old;
        syncAll(); // Rebuild unresolved lists in the restored pre-command namespace.
        throw;
    }
    // Erase the bin record only after the restore is accepted.
    bin.erase(i);
    // Print the final absolute path, including any collision suffix.
    out<<"restored "<<n->path;
    if(n->name!=old){
        out<<" (";
        // Explain root fallback when the former folder is also in the bin.
        if(!item.original->live)out<<"its folder is not available; ";
        // Identify the occupied original name that required a suffix.
        out<<old<<" was taken)";
    // If there was no collision, identify the unavailable folder by path.
    }else if(!item.original->live)out<<" (its folder "<<item.from<<" is not available)";
    out<<"\n";
}
void Engine::emptyBin(){
    // An empty bin cannot free any files or commits.
    if(!bin.size()){out<<"the bin is empty\n";return;}
    // Remember item and document counts separately because an item can be a folder.
    int items=bin.size(),before=files.size();
    // Recursively destroy every detached subtree and purge surviving registries.
    while(trash.children.size())destroy(trash.children.pop(),true);
    // Drop the bin records after their subtrees are gone.
    while(bin.size())bin.pop();
    // Report the number of top-level deleted items.
    out<<"emptied the bin: "<<plural(items,"item","items")<<" deleted permanently, "
       // The difference in file counts includes documents nested inside deleted folders.
       <<plural(before-files.size(),"document","documents")<<" freed\n";
}
static ID bytes(Entry* n){
    ID size=0;
    // Count raw text bytes plus one newline per working line.
    n->doc->text.each([&](Line* l){size+=l->text.size()+1;});
    return size;
}
void Engine::properties(Entry* n){
    // Reject folder requests before accessing document fields.
    require(n->doc!=nullptr,"only files have properties");
    Doc& d=*n->doc;
    // Print name, final extension and the current number of working lines.
    out<<"name: "<<n->name<<"\nextension: "<<ext(n->name)<<"\nlines: "<<d.text.size()
       // Print byte size, last saved tick and star state on separate lines.
       <<"\nsize: "<<bytes(n)<<" bytes\nlast modified: t="<<d.modified<<"\nstarred: "<<(d.starred?"yes":"no")<<"\n";
}
void Engine::list(const string& key,bool descending){
    // Cache each comparison key so sorting does not repeatedly rescan a document.
    struct Row{Entry* n;int group;string key;ID value;};
    Array<Row> rows;
    // Start in creation order to make stable ties meaningful.
    for(int i=0;i<folder->children.size();++i){
        Entry* n=folder->children[i];
        // Assign groups in the order starred files, folders, then ordinary files.
        Row r{n,n->doc?(n->doc->starred?0:2):1,lower(n->name),0};
        if(n->doc){
            // Sort extension strings case-insensitively.
            if(key=="ext")r.key=lower(ext(n->name));
            // Compute each size key once before sorting.
            if(key=="size")r.value=bytes(n);
            // Use the deterministic saved tick for modification-time ordering.
            if(key=="modified")r.value=n->doc->modified;
        }
        // Keep the display entry together with its cached keys.
        rows.push(r);
    }
    stableSort(rows,[&](const Row& a,const Row& b){
        // Give grouping precedence over the user's requested sort.
        if(a.group!=b.group)return a.group<b.group;
        // Always order folders alphabetically regardless of the file sort direction.
        if(a.group==1)return a.key<b.key;
        // Numeric keys compare numerically in the requested direction.
        if(key=="size"||key=="modified")return descending?a.value>b.value:a.value<b.value;
        // String keys compare lexicographically and a tie preserves the initial order.
        return descending?a.key>b.key:a.key<b.key;
    });
    for(int i=0;i<rows.size();++i){
        Entry* n=rows[i].n;
        // Show a leading star only on a starred file.
        out<<(n->doc&&n->doc->starred?"* ":"  ")<<n->name;
        // Append the file's working-line count, byte size and saved tick.
        if(n->doc)out<<"  "<<plural(n->doc->text.size(),"line","lines")<<"  "<<bytes(n)<<" B  t="<<n->doc->modified;
        // A trailing slash identifies a folder in the listing.
        else out<<"/";
        out<<"\n";
    }
}
