#include "../model.hpp" // Test the same headers linked into the console application.
namespace{
// Count each assertion that runs, including assertions inside stress loops.
int cases=0;
void expect(bool passed,const string& which){
    // Increment before testing so each executed check contributes to the total.
    ++cases;
    // Stop at the first failure and identify the exact property.
    if(!passed)throw "failed: "+which;
}
void containers(){
    // Start with the handwritten growable array.
    Array<int> a;
    for(int i=0;i<257;++i)a.push(i); // Cross seven growth boundaries.
    // Copy all elements into independently owned storage.
    Array<int> copy=a;
    // Remove one element only from the copy.
    copy.erase(100);
    // Insert a replacement in the same position.
    copy.insert(100,999);
    // Verify the original stayed intact and the copy retained its length.
    expect(a[100]==100&&copy[100]==999&&copy.size()==257,"array owns independent storage");
    // Use the same numbers to compare LIFO and FIFO behaviour.
    Stack<int> stack;
    Ring<int> queue;
    // Fill a stack and a full four-slot ring.
    for(int i=0;i<4;++i){queue.push(i);stack.push(i);}
    // Remove the earliest two items so the ring front is away from zero.
    expect(queue.pop()==0&&queue.pop()==1,"FIFO front");
    for(int i=4;i<=8;++i)queue.push(i); // Wrap the front, then grow while wrapped.
    // Indexed reads after wrapping and resizing must still return FIFO order.
    for(int i=0;i<7;++i)expect(queue.get(i)==i+2,"ring preserves logical order");
    // Verify that the last item pushed is the first one popped.
    for(int i=3;i>=0;--i)expect(stack.pop()==i,"stack is LIFO");
    // Drain the queue completely to test an empty nonzero-front ring.
    while(queue.size())queue.pop();
    // Enqueue again after the queue was emptied.
    queue.push(25);
    // Verify its next pop retrieves the newly enqueued value.
    expect(queue.pop()==25,"empty ring can be reused");
    Map<ID,int> map;
    for(int i=0;i<200;++i)map.put(ID(i)*16,i); // Start with many keys in the same chain.
    // Look up every colliding key after multiple table expansions.
    for(int i=0;i<200;++i)expect(map.find(ID(i)*16)&&*map.find(ID(i)*16)==i,"rehash retains collision chains");
    // Updating an existing value should preserve the total number of keys.
    map.put(16,71);
    // Remove a member of a collision chain without losing its neighbours.
    map.erase(32);
    // Verify the overwrite, deletion and logical count together.
    expect(map.size()==199&&*map.find(16)==71&&!map.find(32),"overwrite and unlink");
    // Remember original order independently of the repeated sorting key.
    struct Item{int priority,order;};
    Array<Item> items;
    // Alternate between two priorities so equal elements start interleaved.
    for(int i=0;i<20;++i)items.push({i%2,i});
    // Sort descending on priority alone.
    stableSort(items,[](Item x,Item y){return x.priority>y.priority;});
    // Check ascending original order within each descending-priority group.
    for(int i=0;i<20;++i)expect(items[i].order==(i<10?2*i+1:2*(i-10)),"stable descending order");
    // Define integer ordering for this bounded-heap unit test.
    struct Less{bool operator()(int x,int y)const{return x<y;}};
    // Retain at most three values as new candidates arrive.
    BoundedHeap<int,Less> heap(3);
    // Use the five scores from the worked example scaled to integers.
    int scores[]={10,71,5,40,92};
    // Submit them in their original arrival order.
    for(int score:scores)heap.offer(score);
    // Removing the retained values must yield the three highest in ascending order.
    expect(heap.pop()==40&&heap.pop()==71&&heap.pop()==92,"bounded top three");
}
void trees(){
    // This is the order-statistic AVL under test.
    Text tree;
    // Use plain array insertion and deletion as an independent reference for order.
    Array<ID> oracle;
    // A fixed seed makes every failing tree shape reproducible.
    Word state=73;
    // Give 450 distinct numbers to nodes inserted at varied positions.
    for(ID id=1;id<=450;++id){
        // Advance the independent test generator.
        state=state*1664525u+1013904223u;
        // Choose a zero-based slot, including the append position.
        int at=static_cast<int>(state%static_cast<Word>(oracle.size()+1));
        // Update the simple model using zero-based indexing.
        oracle.insert(at,id);
        // Update the AVL using the same position translated to a one-based rank.
        tree.insert(at+1,id,num(id),"a");
        // Verify every node's invariants after each insertion.
        tree.check("insertion");
    }
    // Keep deleting until both implementations are empty.
    while(oracle.size()){
        // Advance the generator before choosing the next deletion position.
        state=state*1664525u+1013904223u;
        // Choose only an existing slot for this deletion.
        int at=static_cast<int>(state%static_cast<Word>(oracle.size()));
        // Look up the same one-based position in the AVL.
        Line* l=tree.select(at+1);
        // Compare the independently expected ID, its calculated rank and its hash lookup.
        expect(l->id==oracle[at]&&Text::rank(l)==at+1&&tree.find(l->id)==l,"rank/select against plain array");
        // Create the same kind of deletion operation that the editor would record.
        Op op;
        // Address this deletion by LineID.
        op.id=l->id;op.kind=DeleteLine;
        // Execute the deletion through the normal replay path.
        tree.apply(op);
        // Require its ID entry to disappear immediately.
        expect(!tree.find(op.id),"erased ID removed");
        // Verify balancing and parent-pointer repair after each deletion.
        tree.check("deletion");
        // Remove the corresponding element from the independent reference array.
        oracle.erase(at);
    }
    // Start a separate B+ tree for split, duplicate and range-scan tests.
    Index index;
    for(int i=0;i<200;++i){
        // Generate a permutation of 200 different token keys.
        string key="w"+num((i*73)%200);
        // Insert out-of-order postings, including the same pair twice on purpose.
        index.update(key,{2,5},true);index.update(key,{1,6},true);index.update(key,{2,5},true);
        // Verify node fill, separators, leaf depth, linked order and posting order.
        index.check();
    }
    // Count distinct keys reached through horizontal leaf links.
    int keys=0;
    // Begin at the first key with prefix w1 and follow only its matching range.
    index.scan("w1",true,[&](const string&,const Array<Posting>& p){
        // Each key should have one posting per document in ascending FileID order.
        ++keys;expect(p.size()==2&&p[0].file==1&&p[1].file==2,"sorted unique postings");
    });
    // Expect w1, w10 through w19, and w100 through w199.
    expect(keys==111,"linked-leaf prefix range");
    // Permanently remove one document's postings across the leaf chain.
    index.purge(1);
    for(int i=0;i<200;++i){
        // Delete the remaining document's posting from each key in a different permutation.
        index.update("w"+num((i*37)%200),{2,5},false);
        index.check(); // Borrow, merge and collapse all the way to the empty root leaf.
    }
    // Reset the visit count before inspecting the empty result.
    keys=0;
    // An empty prefix would visit every remaining key.
    index.scan("",true,[&](const string&,const Array<Posting>&){++keys;});
    // No key should remain after removing all postings.
    expect(keys==0,"empty B+ root");
}
void probabilistic(){
    // Check known FNV-1a and multiplicative integer hash values.
    expect(hashKey("hello")==0x4f9f2cabu&&hashKey(ID(9))==2415085369u,"specified 32-bit hashes");
    // Build a small bit filter with three positions per query.
    Filter plain(7,3);
    // Mark the three positions of a known word.
    plain.probe("eggs",1);
    // Copy the filter just as a new commit copies its parent's bits.
    Filter child=plain;
    // The copied filter must recognize the word added to its parent.
    expect(child.probe("eggs"),"copied head filter");
    // Force every word onto the same counter to test saturation.
    Filter counts(1,1,true);
    // More than fifteen inserts should still leave a valid saturated counter.
    for(int i=0;i<20;++i)counts.probe(num(i),1);
    // Remove every test word after the counter has saturated.
    for(int i=0;i<20;++i)counts.probe(num(i),-1);
    // The sticky counter stays saturated and can subsequently yield stale positives.
    expect(counts.saturated()==1&&counts.probe("other"),"sticky saturation survives removals");
    // Reproduce the rounded theoretical rate from the assignment.
    expect(percent2(power(occupied(0.7),7))=="0.82%","false-positive formula");
}
}
int main(){
    // Run the three groups and print the number of executed assertions on success.
    try{containers();trees();probabilistic();cout<<cases<<" assertions passed\n";return 0;}
    // Return a nonzero process status and a named diagnostic on the first failure.
    catch(const string& error){cout<<error<<"\n";return 1;}
}
