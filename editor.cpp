#include "engine.hpp"
void Engine::edit(const string& author,const string& verb,const string& position,const string& input){
    // Resolve the open file before touching the command arguments.
    Entry* n=current();
    // Work on this document's text, staging queue and head.
    Doc& d=*n->doc;
    // Require a nonempty alphanumeric author of at most sixteen characters.
    require(author.size()<=16&&word(author),"invalid author \""+author+"\"");
    // Copy the user's input so embed can convert a path into stored markup.
    string value=input;
    // Read the current line count once from the AVL root.
    int lines=d.text.size();
    // All three commands allocate a new LineID and need space for another line.
    bool adding=verb=="add"||verb=="insert"||verb=="embed";
    if(verb=="embed"){
        // Validate the path embedded in the new line.
        require(targetName(input),"invalid name \""+input+"\"");
        // Resolve a live target relative to the document that owns the embed.
        Entry* dest=target(n,input);
        if(dest){
            // Search from the target back to the source before appending anything.
            auto route=embeds.path(dest->doc->slot,d.slot);
            // The new edge would complete this route into a cycle, so refuse the edit.
            if(route.size())throw string("embed rejected, it would create a cycle")+cycleText(route);
        }
        // Store the embed as ordinary line text for replay and display.
        value="{{embed:"+input+"}}";
    }
    // Enforce the text limit before allocating a LineID or recording a change.
    require(characters(value)<=200,"line text is longer than 200 characters");
    // Even staged inserts count towards the document's working-line limit.
    if(adding)require(lines<5000,"limit of 5000 lines per document reached");
    // Appends are insertions just past the last existing line.
    bool append=verb=="add"||verb=="embed";
    bool negative=!append&&position.size()>1&&position[0]=='-';
    ID pos=append?static_cast<ID>(lines)+1:number(negative?position.substr(1):position);
    string shown=negative?position:num(pos); // Preserve the sign in a range diagnostic.
    // Include the current size in position errors.
    string detail=" (the document has "+plural(lines,"line","lines");
    // Insertion accepts the first position and the position after the final line.
    if(adding)require(!negative&&pos>=1&&pos<=static_cast<ID>(lines)+1,"cannot insert at line "+shown+detail+"; use 1 to "+num(lines+1)+")");
    // Editing and deleting require a line that already exists.
    else require(!negative&&pos>=1&&pos<=static_cast<ID>(lines),"line "+shown+" does not exist"+detail+")");
    int at=static_cast<int>(pos); // The validated position fits in 1..5001.
    // One reversible operation describes the entire command.
    Op op;
    // Convert the console verb to one of the three stored operation types.
    op.kind=adding?InsertLine:(verb=="delete"?DeleteLine:EditLine);
    op.author=author; // A delete retains its actor for the commit's author list.
    // Reserve the next global line identity for this successful insertion.
    if(adding)op.id=nextLine;
    else{
        // Convert the user's one-based position into the existing AVL node.
        Line* old=d.text.select(at);
        // Copy stable identity, previous text and previous author for replay and undo.
        op.id=old->id;op.oldText=old->text;op.oldAuthor=old->author;
    }
    // Save the preceding LineID for insertion or for undoing a deletion.
    if(op.kind!=EditLine&&at>1)op.prev=d.text.select(at-1)->id;
    // Keep the replacement text; deletion supplies an empty replacement.
    op.newText=value;
    // Apply immediately so the user can see unsaved work.
    d.text.apply(op);
    // Record the same operation for later save or discard.
    d.staged.push(op);
    if(adding)++nextLine; // Rejected edits never consume an ID.
    // Print the operation type and stable LineID, independent of the current rank.
    out<<"staged "<<(adding?"InsertLine":(op.kind==EditLine?"EditLine":"DeleteLine"))<<"(L"<<op.id<<")\n";
    // Inspect each new token and print warnings without stopping the edit.
    if(op.kind!=DeleteLine)blocklist.scan(value,at,&out,true);
}
void Engine::save(){
    Entry* n=current();
    Doc& d=*n->doc;
    // Freeze the number of queued edits for the confirmation message.
    int count=d.staged.size();
    // An empty queue creates no new commit and consumes no CommitID.
    if(!count){out<<"nothing to save\n";return;}
    // Start the tentative reference counts from the saved document state.
    Refs refs=d.refs;
    Refs missing=d.missing; // Keep tentative unresolved names private until validation succeeds.
    // Work on graph copies so a rejected cycle cannot partially publish graph changes.
    Graph candidateLinks=links,candidateEmbeds=embeds;
    for(int i=0;i<count;++i){
        // Count markup removed and added by this particular saved operation.
        Refs delta=referenceDelta(d.staged.get(i));
        Edges changed[2]; // Combine aliases such as [[x]] and [[/x]] before updating an edge.
        for(int j=0;j<delta.size();++j){
            const Ref& ref=delta[j]; // This spelling changed in the saved operation.
            alter(refs,ref.target,ref.embed,ref.count); // Preserve the raw saved reference count.
            Entry* dest=target(n,ref.target); // Resolve only changed markup.
            if(!dest){alter(missing,ref.target,ref.embed,ref.count);continue;}
            Edges& batch=changed[ref.embed]; // Keep links and embeds in independent graphs.
            int slot=dest->doc->slot;
            int at=edgeIndex(batch,slot); // An alias may already contribute to this destination.
            if(at<0)batch.push({slot,ref.count});
            else batch[at].count+=ref.count;
        }
        for(int type=0;type<2;++type){
            Graph& graph=type?candidateEmbeds:candidateLinks;
            for(int j=0;j<changed[type].size();++j){
                Edge deltaEdge=changed[type][j]; // Net occurrence change for one resolved neighbour.
                int at=edgeIndex(graph.out[d.slot],deltaEdge.slot);
                int old=at<0?0:graph.out[d.slot][at].count;
                graph.set(d.slot,deltaEdge.slot,old+deltaEdge.count); // Update both adjacency directions.
            }
        }
    }
    // Validate the entire resulting embed graph before changing the live index or head.
    checkNewCycles(candidateEmbeds,embeds,"save rejected, it would create an embed cycle");
    // Apply the saved token differences to the global posting lists.
    for(int i=0;i<count;++i)indexOp(index,d.file,d.staged.get(i));
    // Publish both validated graphs and the updated saved references.
    links=candidateLinks;embeds=candidateEmbeds;d.refs.swap(refs);
    d.missing.swap(missing); // Publish unresolved counts together with resolved edges.
    // Keep the old head long enough to transfer its ownership correctly.
    Commit* previous=d.head;
    // Create the new immutable version and transfer the staging buffer into it.
    d.head=history.make(previous,now(),&d.staged);
    // Drop the former document-head reference; the new child now keeps the parent alive.
    history.release(previous);
    // Record this save's deterministic command tick as the modification time.
    d.modified=now();
    // Report the ID and number of operations captured in the commit.
    out<<"saved c"<<d.head->id<<" ("<<plural(count,"op","ops")<<")\n";
}
void Engine::discard(){
    Doc& d=*current()->doc;
    // Capture the number of unsaved edits before undoing them.
    int count=d.staged.size();
    // An already clean document needs no work.
    if(!count){out<<"nothing to discard\n";return;}
    // Undo newest first so the anchor needed by an older inverse is restored in time.
    for(int i=count-1;i>=0;--i)d.text.apply(d.staged.get(i),true);
    // Use an empty ring to take ownership of the former staging storage.
    Ring<Op> old;
    old.swap(d.staged); // Destruction releases the entire discarded operation queue.
    // Report exactly how many operations were reversed.
    out<<"discarded "<<plural(count,"staged op","staged ops")<<"\n";
}
void Engine::display(Entry* n,int depth,bool active[50],int& blocked){
    Doc& d=*n->doc;
    active[d.slot]=true; // A sibling expansion may visit the same document after we unwind.
    // Count visible lines only within the current document.
    int line=0;
    // Visit the working AVL in document order, including unsaved edits.
    d.text.each([&](Line* l){
        // Advance the local one-based displayed line number.
        ++line;
        if(!depth){
            // Number only the top-level document's lines.
            out<<line<<" ";
            // Count a flagged line once even if multiple words match.
            if(blocklist.scan(l->text,line,nullptr,false))++blocked;
        // Insert four spaces for each active level of embedding.
        }else out<<string(static_cast<string::size_type>(4*depth),' ');
        // Show the author who last wrote this line and the exact stored text.
        out<<"["<<l->author<<"] "<<l->text<<"\n";
        // Print the eighth level but stop expanding its outgoing embeds.
        if(depth>=8)return;
        // Examine references within the displayed working line.
        markup(l->text,[&](const string& name,bool embed){
            // A normal link does not display its target's text.
            if(!embed)return;
            // Resolve the embed from the current source folder.
            Entry* child=target(n,name);
            // An unresolved embed has no lines to expand.
            if(!child)return;
            // Detect a cycle on the current expansion path, including unsaved edits.
            if(active[child->doc->slot])out<<string(4*(depth+1),' ')<<"[embed cycle skipped]\n";
            // Recursively display the referenced document one level deeper.
            else display(child,depth+1,active,blocked);
        });
    });
    // Unmark the vertex so later sibling embeds may expand it independently.
    active[d.slot]=false;
    // Print the status only once, after the outermost document.
    if(!depth)out<<n->name<<" | head c"<<d.head->id<<" | "<<plural(line,"line","lines")
        // Report staged operation count and distinct outgoing link neighbours.
        <<" | staged "<<d.staged.size()<<" | links out "<<links.out[d.slot].size()
        // Report distinct incoming neighbours and flagged outer-document lines.
        <<" | backlinks "<<links.in[d.slot].size()<<" | blocked "<<blocked<<"\n";
}
void Engine::authors(){
    // Preserve authors in first-appearance order during counting.
    Array<string> order;
    // Tally each author's number of current lines by name.
    Map<string,int> counts;
    current()->doc->text.each([&](Line* l){
        // Determine whether this is the first line seen for this author.
        int* seen=counts.find(l->author);
        // An existing author gains one more line.
        if(seen)++*seen;
        // Initialize a new count and remember where this author first appeared.
        else{counts.put(l->author,1);order.push(l->author);}
    });
    // Print the independently counted totals in document encounter order.
    for(int i=0;i<order.size();++i)out<<order[i]<<" "<<plural(*counts.find(order[i]),"line","lines")<<"\n";
}
void Engine::log(){
    // Follow first parents from newest to oldest without changing the current head.
    for(Commit* c=current()->doc->head;c;c=c->parent[0]){
        // Print the permanent identity, time and depth for this version.
        out<<"c"<<c->id<<" t="<<c->tick<<" depth "<<c->depth;
        // The root has no operation authors to list.
        if(!c->parent[0]){out<<" root\n";continue;}
        // Begin the list of authors associated with operations in this commit.
        out<<" ops "<<c->ops.size()<<"  authors ";
        // Track authors already printed for this commit.
        Map<string,bool> seen;
        for(int i=0;i<c->ops.size();++i){
            // Read the actor recorded in each immutable operation.
            const string& name=c->ops.get(i).author;
            // Skip an author after their first appearance in this commit.
            if(seen.find(name))continue;
            // Put a comma before each author after the first.
            if(seen.size())out<<", ";
            out<<name;
            // Mark the name so a later operation cannot print it twice.
            seen.put(name,true);
        }
        out<<"\n";
    }
}
void Engine::view(const string& id){
    Entry* n=current();
    // Start looking for the requested version at the open document's head.
    Commit* c=n->doc->head;
    // Walk only the first-parent history that view is allowed to display.
    while(c&&"c"+num(c->id)!=id)c=c->parent[0];
    // Reject another branch's version even if its CommitID exists globally.
    require(c!=nullptr,id+" is not in the first-parent history of "+n->name);
    // Build a separate working tree for the read-only historical view.
    Text snapshot;
    // Reconstruct the requested version from its stored operations.
    replay(c,snapshot);
    // Identify the selected version and its reconstructed line count.
    out<<"view "<<id<<" (read-only, "<<plural(snapshot.size(),"line","lines")<<")\n";
    int pos=0;
    // Number and print each historical line without touching the live document.
    snapshot.each([&](Line* l){out<<++pos<<" ["<<l->author<<"] "<<l->text<<"\n";});
}
void Engine::common(Entry* a,Entry* b){
    // Compute the common ancestor and the two lists of unique commits.
    Common result=history.common(a->doc->head,b->doc->head);
    // Independent roots have no common version to report.
    require(result.best!=nullptr,a->name+" and "+b->name+" share no common ancestor");
    // Show the selected ancestor and its depth.
    out<<"common ancestor: c"<<result.best->id<<" (depth "<<result.best->depth<<")\n";
    // Give a separate ahead count for each document.
    for(int i=0;i<2;++i){
        // This side's list contains only commits unreachable from the other head.
        auto& unique=result.only[i];
        // Print the document and its count with singular or plural wording.
        out<<(i?b:a)->name<<" is "<<plural(unique.size(),"commit","commits")<<" ahead";
        // Append the IDs only when there is at least one unique commit.
        if(unique.size()){
            out<<" (";
            // Print ahead commits in traversal order, separated by commas.
            for(int j=0;j<unique.size();++j)out<<(j?", ":"")<<"c"<<unique[j]->id;
            out<<")";
        }
        out<<"\n";
    }
}
