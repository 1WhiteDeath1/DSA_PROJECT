#include "engine.hpp"
namespace{
// Merge posting ranges into global (FileID,LineID) order in linear time.
// Fixed-width IDs need eight stable byte passes per field, regardless of the number of hits.
void orderPostings(Array<Posting>& rows){
    if(rows.size()<2)return;
    Array<Posting> scratch=rows; // Reuse one output buffer for every counting pass.
    for(int field=0;field<2;++field){ // Sort by the secondary LineID before the primary FileID.
        for(int shift=0;shift<64;shift+=8){
            int starts[256]={}; // Initially holds counts, then output positions.
            auto digit=[&](Posting row){return static_cast<int>(((field?row.file:row.line)>>shift)&255u);};
            for(int i=0;i<rows.size();++i)++starts[digit(rows[i])]; // Count each byte value.
            int first=0;
            for(int& count:starts){
                int frequency=count;
                count=first; // Convert the frequency into the group's first output position.
                first+=frequency;
            }
            for(int i=0;i<rows.size();++i)scratch[starts[digit(rows[i])]++]=rows[i]; // Stable scatter.
            rows.swap(scratch); // Continue the next byte pass on the newly ordered rows.
        }
    }
}
}
void Engine::search(string term){
    // A trailing star requests a prefix range.
    bool prefix=!term.empty()&&term.back()=='*';
    // Remove the syntax marker so only the actual prefix is validated.
    if(prefix)term.pop_back();
    // Require exactly one nonempty alphanumeric term.
    require(word(term),"search takes one word or a prefix ending in *");
    // Use the same normalization that indexed the document tokens.
    term=lower(term);
    // Remember which live FileID slots may contain this exact word.
    bool passed[50]={};
    // Count live documents and the subset their filters admit.
    int total=0,yes=0;
    for(int i=0;i<files.size();++i)if(files[i]->live){
        Doc& d=*files[i]->doc;
        // Binned documents never contribute to this total.
        ++total;
        // Exact terms probe head filters; prefix queries admit all live documents.
        if(prefix||d.head->bloom.probe(term)){passed[d.slot]=true;++yes;}
    }
    // If every filter rejects, no B+ lookup is necessary.
    if(!yes){out<<"no matches\n";return;}
    // Count surviving working-line matches and the distinct documents they occupy.
    int matches=0,documents=0;
    // Sorted FileIDs let the report count documents by detecting a change.
    ID last=0;
    auto print=[&](Posting p){
        // Resolve this posting's permanent FileID to a document.
        auto hit=byFile.find(p.file);
        // Suppress binned or Bloom-rejected documents.
        if(!hit||!passed[(*hit)->doc->slot])return;
        Entry* n=*hit;
        // Resolve the stable line identity against the current working tree.
        Line* line=n->doc->text.find(p.line);
        if(!line)return; // A saved posting may name a currently staged deletion.
        // Count a document only on its first displayed posting.
        if(last!=p.file){last=p.file;++documents;}
        // Count the working line that will actually be printed.
        ++matches;
        // Calculate the current rank and print the current author and text.
        out<<label(n)<<":"<<Text::rank(line)<<" ["<<line->author<<"] "<<line->text<<"\n";
    };
    // Prefix hits from different keys can contain the same document and line.
    Array<Posting> gathered;
    // Descend to the first matching key and visit its posting list.
    index.scan(term,prefix,[&](const string&,const Array<Posting>& list){
        for(int i=0;i<list.size();++i){
            // Collect prefix hits so they can be combined and deduplicated.
            if(prefix)gathered.push(list[i]);
            else print(list[i]); // Exact postings already have the required order.
        }
    });
    if(prefix){
        // Group duplicate FileID/LineID pairs together.
        orderPostings(gathered);
        // Print the first of each group to report one match per distinct line.
        for(int i=0;i<gathered.size();++i)if(!i||before(gathered[i-1],gathered[i]))print(gathered[i]);
    }
    // A Bloom positive can still produce an empty exact result.
    if(!matches){out<<"no matches\n";return;}
    // Report both counts after filtering and deduplication.
    out<<plural(matches,"match","matches")<<" in "<<plural(documents,"document","documents")<<" (bloom: ";
    // Prefixes cannot be tested by a whole-word Bloom filter.
    if(prefix)out<<"skipped for prefix queries";
    // Report how many live head filters passed for an exact query.
    else out<<yes<<" of "<<plural(total,"document","documents")<<" passed";
    out<<")\n";
}
void Engine::related(int hops){
    // Breadth-first traversal starts at the open document.
    int start=current()->doc->slot;
    // A per-query visited set prevents cycles and duplicate output.
    bool seen[50]={};
    // Each FIFO entry carries its graph distance as well as its vertex.
    struct Visit{int at,distance;};
    Ring<Visit> queue;
    // Enqueue the starting vertex at distance zero.
    queue.push({start,0});
    // Mark the source so a cycle never reports it as its own neighbour.
    seen[start]=true;
    while(queue.size()){
        // Take the oldest vertex, preserving breadth-first order.
        Visit v=queue.pop();
        // Do not traverse beyond the requested link distance.
        if(v.distance>=hops)continue;
        // Walk outgoing links in first-created order.
        auto& list=links.out[v.at];
        for(int i=0;i<list.size();++i){
            int dest=list[i].slot;
            // Ignore an already discovered destination.
            if(seen[dest])continue;
            seen[dest]=true; // Mark at enqueue time so parallel paths print a vertex once.
            // Enqueue newly reached vertices for the next breadth level.
            queue.push({dest,v.distance+1});
            // Print the distance and resolved display name immediately upon discovery.
            out<<v.distance+1<<" "<<label(slots[dest])<<"\n";
        }
    }
}
namespace{
struct Shingles{
    // The exact set is the reference result used to measure Bloom overestimation.
    Map<string,bool> exact;
    // Keep the distinct shingles iterable without depending on hash bucket order.
    Array<string> words;
    // Allocate the filter once the exact number of distinct shingles is known.
    Filter* filter=nullptr;
    // Release this document's temporary similarity filter.
    ~Shingles(){delete filter;}
    void build(Entry* n){
        // Retain the preceding two tokens, including across line boundaries.
        string first,second;
        n->doc->text.each([&](Line* l){
            // Process each token in order so punctuation cannot become part of a shingle.
            tokens(l->text,[&](const string& third){
                // A third token completes a window only after two predecessors exist.
                if(!first.empty()){
                    // Join the three tokens with exactly two single spaces.
                    string key=first+" "+second+" "+third;
                    // Add a distinct shingle only once to both exact and iterable storage.
                    if(!exact.find(key)){exact.put(key,true);words.push(key);}
                }
                first=second;second=third; // The window stays open across line breaks.
            });
        });
        // Documents with fewer than three tokens cannot enter any pair.
        if(!words.size())return;
        // Allocate ten bits per distinct shingle and seven hash probes per shingle.
        filter=new Filter(10*words.size(),7);
        // Insert every distinct shingle into the probabilistic filter.
        for(int i=0;i<words.size();++i)filter->probe(words[i],1);
    }
};
// Store an exact numerator and denominator for deterministic score comparisons.
struct Fraction{int hits=0,total=1;};
// Cross multiplication compares fractions without premature rounding.
bool smaller(Fraction a,Fraction b){return ID(a.hits)*b.total<ID(b.hits)*a.total;}
// Round only for display; doubling the numerator implements halves-up rounding.
int rounded(Fraction value){return static_cast<int>((ID(200)*value.hits+value.total)/(ID(2)*value.total));}
// Keep both scores and the visitation order for a stable tie break.
struct PairScore{Entry* a;Entry* b;Fraction approx,exact;int visit;};
struct LessScore{
    bool operator()(const PairScore& a,const PairScore& b)const{
        // A lower estimate is worse for purposes of the bounded min-heap.
        if(smaller(a.approx,b.approx))return true;
        // A higher estimate wins immediately.
        if(smaller(b.approx,a.approx))return false;
        return a.visit>b.visit; // With equal scores the later pair loses.
    }
};
void measure(Shingles& a,Shingles& b,Fraction& approx,Fraction& exact){
    // Count filter positives and confirmed set membership separately.
    int hits=0,real=0;
    // Probe all distinct shingles of the first document against the second.
    for(int i=0;i<a.words.size();++i){
        const string& key=a.words[i];
        // Every possible Bloom hit contributes to the estimate.
        if(b.filter->probe(key))++hits;
        // Only confirmed membership contributes to the exact containment score.
        if(b.exact.find(key))++real;
    }
    // The denominator is the source document's distinct-shingle count.
    Fraction estimated{hits,a.words.size()},actual{real,a.words.size()};
    // Retain the larger of both directional estimates.
    if(smaller(approx,estimated))approx=estimated;
    // Independently retain the larger of both exact directions.
    if(smaller(exact,actual))exact=actual;
}
}
void Engine::similar(int k,int threshold){
    // Validate the rank limit and threshold before allocating report storage.
    require(k>0&&threshold<=100,"similar needs a positive k and a percentage from 0 to 100");
    Shingles sets[50]; // At most 50 documents; each set releases its own filter.
    // Build each live document's pair-comparison data only once.
    for(int i=0;i<files.size();++i)if(files[i]->live)sets[i].build(files[i]);
    // Limit retained results to k even when many pairs pass the threshold.
    BoundedHeap<PairScore,LessScore> heap(k);
    // Assign a deterministic visitation number to every eligible pair.
    int visit=0;
    // Visit pairs in ascending FileID order with distinct endpoints.
    for(int i=0;i<files.size();++i)for(int j=i+1;j<files.size();++j){
        // Skip binned documents and documents with no complete shingle.
        if(!sets[i].filter||!sets[j].filter)continue;
        // Initialize both fractions to zero and record the pair's tie-break position.
        PairScore row{files[i],files[j],{},{},visit++};
        // Measure how much of the first document occurs in the second.
        measure(sets[i],sets[j],row.approx,row.exact);
        // Reverse the direction to detect a short copied passage in a longer document.
        measure(sets[j],sets[i],row.approx,row.exact);
        // Compare against the unrounded threshold before offering the pair to the heap.
        if(!smaller(row.approx,{threshold,100}))heap.offer(row);
    }
    // Use a single explanatory line when no pair qualifies.
    if(!heap.size()){out<<"no pairs at or above "<<threshold<<"%\n";return;}
    // Reverse the heap's worst-to-best removal order.
    Stack<PairScore> descending;
    // Remove all retained rows into the stack.
    while(heap.size())descending.push(heap.pop());
    // Label the estimate, exact value and optional relationship note.
    out<<"rank  A  B  bloom  exact  note\n";
    int rank=0;
    while(descending.size()){
        // Retrieve the highest remaining score first.
        auto row=descending.pop();
        // Round and display the two scores only after selecting the top k.
        out<<++rank<<"  "<<label(row.a)<<"  "<<label(row.b)<<"  "<<rounded(row.approx)<<"%  "<<rounded(row.exact)<<"%";
        // Look up fork ancestry for each pair actually printed.
        Commit* shared=forkPoint[row.a->doc->slot][row.b->doc->slot];
        // Show the ancestor ID only when the two histories intersect.
        if(shared)out<<"  fork-related (LCA c"<<shared->id<<")";
        out<<"\n";
    }
}
