#include "engine.hpp"
namespace{
// Make a unique exact key from both stable IDs and the indexed token.
string keyFor(ID file,ID line,const string& token){return num(file)+":"+num(line)+":"+token;}
void compareEdges(const Edges& got,const Edges& want,const string& name){
    // Compare the number of distinct neighbours before checking individual counts.
    invariant(got.size()==want.size(),"graph-degree",name);
    for(int i=0;i<want.size();++i){
        // Locate the independently reconstructed destination in the stored adjacency list.
        int at=edgeIndex(got,want[i].slot);
        // Require both the edge and its exact number of occurrences.
        invariant(at>=0&&got[at].count==want[i].count,"graph-multiplicity",name);
    }
}
void addReference(Graph& g,int a,int b){
    // Look for an existing edge while reconstructing a graph from saved text.
    int i=edgeIndex(g.out[a],b);
    // Start its count at zero on the first occurrence.
    int count=i<0?0:g.out[a][i].count;
    // Accumulate this occurrence in both adjacency directions.
    g.set(a,b,count+1);
}
}
void Engine::check(){
    index.check(); // Check structure independently of the saved content expected below.
    // Verify the exact blocked words against their counting Bloom positions.
    blocklist.check();
    // Start independent empty graphs for the reconstruction.
    Graph rebuiltLinks,rebuiltEmbeds;
    // Collect document-head references before adding references from child commits.
    Map<ID,int> heads;
    // Accumulate the exact set of postings the saved versions should generate.
    Map<string,bool> expectedPostings;
    // Include binned files since they still own text, history and hidden postings.
    for(int i=0;i<files.size();++i){
        Entry* n=files[i];
        Doc& d=*n->doc;
        // Verify that both permanent and compact IDs resolve to the same entry.
        invariant(byFile.find(d.file)&&*byFile.find(d.file)==n&&slots[d.slot]==n,"file-map",n->name);
        // Verify the live absolute path identifies this exact explorer object.
        if(n->live)invariant(paths.find(n->path)&&*paths.find(n->path)==n,"path-table",n->path);
        // Check AVL order-statistic metadata, balance, parent pointers and ID lookup.
        d.text.check(n->name);
        // Every document, including an empty one, must have a saved head.
        invariant(d.head!=nullptr,"missing-head",n->name);
        // Read the number of other document heads already using this commit.
        int* refs=heads.find(d.head->id);
        // Count the current document's ownership of its head.
        heads.put(d.head->id,refs?*refs+1:1);
        // Use a separate text tree to reconstruct the committed version.
        Text saved;
        replay(d.head,saved); // Working edits must never enter the expected saved index.
        // Collect raw names too, so an unresolved target cannot silently disappear.
        Refs refsInText;
        Refs missingInText; // Independent expected list of unresolved saved references.
        // Walk the reconstructed saved lines in document order.
        saved.each([&](Line* l){
            tokens(l->text,[&](const string& token){
                // A negative for a token present in the head is forbidden.
                invariant(d.head->bloom.probe(token),"head-bloom",n->name+" "+token);
                // Expect exactly one posting for each distinct token on this line.
                expectedPostings.put(keyFor(d.file,l->id,token),true);
            });
            // Extract link and embed markup directly from the replayed version.
            markup(l->text,[&](const string& name,bool embed){
                // Count occurrences even when they currently have no live target.
                alter(refsInText,name,embed,1);
                // A binned source contributes no live graph edges.
                Entry* dest=n->live?target(n,name):nullptr;
                // Accumulate the expected direction and multiplicity for a resolved target.
                if(dest)addReference(embed?rebuiltEmbeds:rebuiltLinks,d.slot,dest->doc->slot);
                else if(n->live)alter(missingInText,name,embed,1);
            });
        });
        // Require the stored and reconstructed lists to have equally many target spellings.
        invariant(refsInText.size()==d.refs.size(),"saved-references",n->name);
        invariant(missingInText.size()==d.missing.size(),"unresolved-size",n->name);
        for(int j=0;j<d.missing.size();++j){
            const Ref& ref=d.missing[j]; // Verify the stored name, kind and occurrence count.
            int at=refIndex(missingInText,ref.target,ref.embed);
            invariant(at>=0&&missingInText[at].count==ref.count,"unresolved-list",n->name+" "+ref.target);
        }
        for(int j=0;j<d.refs.size();++j){
            auto& ref=d.refs[j];
            // Look up this stored spelling and graph type in the independent reconstruction.
            int at=refIndex(refsInText,ref.target,ref.embed);
            // Check its occurrence count even if resolution is currently broken.
            invariant(at>=0&&refsInText[at].count==ref.count,"unresolved-or-resolved-count",n->name+" "+ref.target);
        }
        // Replay staging separately only after validating the saved representation.
        for(int j=0;j<d.staged.size();++j)saved.apply(d.staged.get(j));
        // The saved version plus staged edits must have the actual working line count.
        invariant(saved.size()==d.text.size(),"working-line-count",n->name);
        int pos=0;
        saved.each([&](Line* l){
            // Select the working line at the reconstructed one-based position.
            Line* actual=d.text.select(++pos);
            // Compare permanent identity, author and exact contents.
            invariant(actual&&actual->id==l->id&&actual->author==l->author&&actual->text==l->text,"working-replay",n->name);
        });
    }
    // Verify commit depth, acyclicity, registry membership and actual ownership totals.
    history.check(heads);
    // Walk the global index by leaf links, including postings hidden by the bin.
    index.scan("",true,[&](const string& key,const Array<Posting>& list){
        for(int i=0;i<list.size();++i){
            // Encode the actual posting in the same format as the independent expectation.
            string posting=keyFor(list[i].file,list[i].line,key);
            // Reject any stale, duplicate or invented posting.
            invariant(expectedPostings.find(posting)!=nullptr,"unexpected-posting",posting);
            // Cross it off so leftover expectations reveal omitted postings.
            expectedPostings.erase(posting);
        }
    });
    // After the full scan, every expected posting must have appeared.
    invariant(!expectedPostings.size(),"missing-postings",num(expectedPostings.size()));
    for(int i=0;i<50;++i){
        // Use a file name or a vacant slot number in failure diagnostics.
        string name=slots[i]?slots[i]->name:num(i);
        // Compare outgoing ordinary links against the independent graph.
        compareEdges(links.out[i],rebuiltLinks.out[i],name);
        // Check reverse ordinary links separately to catch a missing backlink.
        compareEdges(links.in[i],rebuiltLinks.in[i],name);
        // Compare outgoing embed counts.
        compareEdges(embeds.out[i],rebuiltEmbeds.out[i],name);
        // Check reverse embed adjacency independently.
        compareEdges(embeds.in[i],rebuiltEmbeds.in[i],name);
        for(int j=0;j<embeds.out[i].size();++j)
            // No destination of an embed edge may be able to reach its source.
            invariant(!embeds.path(embeds.out[i][j].slot,i).size(),"embed-cycle",name);
    }
}
