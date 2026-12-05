#ifndef PAPERTRAIL_CORE_HPP
#define PAPERTRAIL_CORE_HPP
#include <iostream> // Console streams and getline for keyboard input.
#include <string> // Owns text and names; also supplies decimal conversion.
// Bring the permitted string type into scope for names, tokens and line text.
using std::string;
// Use the console output stream without repeating its namespace.
using std::cout;
using ID=unsigned long long; // Line, file, commit and clock numbers never recycle.
// Hash calculations use an unsigned word so overflow wraps predictably.
using Word=unsigned int;
// Stop compilation on a platform with a different integer width.
static_assert(sizeof(Word)==4,"PaperTrail needs a 32-bit unsigned hash word.");
// Verify that IDs have the width required by the specification.
static_assert(sizeof(ID)==8,"PaperTrail needs a 64-bit ID.");
// Convert counters to decimal for paths, error messages and IDs.
inline string num(ID n){return std::to_string(n);}
inline void require(bool ok,const string& reason){
    if(!ok)throw reason; // The command loop prints the error and continues.
}
// Keep structural failures distinguishable from a user's invalid command.
inline void invariant(bool ok,const char* name,const string& detail){
    // Include the failed rule and the exact object that triggered it.
    if(!ok)throw string("INVARIANT FAILED: ")+name+": "+detail;
}
// Exchange two values without std::swap.
template<class T> void exchange(T& a,T& b){
    T temp=a; // Keep the old left value before replacing it.
    // Put the right-hand value on the left.
    a=b;
    // Restore the saved left-hand value on the right.
    b=temp;
}
// A growable array stores its elements in one contiguous allocation.
template<class T> class Array{
    T* data=nullptr; // Only this object owns its buffer.
    // Count the physical slots, including the unused tail.
    int capacity=0;
    // Count only the elements the caller can read.
    int used=0;
public:
    Array()=default;
    // Build a separate buffer so changing a copy cannot affect its source.
    Array(const Array& other){for(int i=0;i<other.size();++i)push(other[i]);}
    Array& operator=(Array other){swap(other);return *this;} // Old storage dies with the copy.
    // Release the buffer and run the destructor of each element.
    ~Array(){delete[] data;}
    void swap(Array& other){
        // Swap owners without duplicating the elements.
        exchange(data,other.data);
        // Move the slot count together with its buffer.
        exchange(capacity,other.capacity);
        // Move the logical element count too.
        exchange(used,other.used);
    }
    int size()const{return used;}
    T& operator[](int i){return data[i];} // Callers pass an existing zero-based index.
    // A const array allows reading a slot but cannot change it through this reference.
    const T& operator[](int i)const{return data[i];}
    void push(T value){
        // Grow only when every allocated slot already holds a live item.
        if(used==capacity){
            int next=capacity?capacity*2:4; // Doubling pays for future appends.
            // Allocate the larger block and initialize every slot.
            T* fresh=new T[next]();
            // Copy each existing element to the same index in the new block.
            for(int i=0;i<used;++i)fresh[i]=data[i];
            // The old block is no longer needed after copying.
            delete[] data;
            // Make the new block the array's owned storage.
            data=fresh;
            // Record how many slots are now available.
            capacity=next;
        }
        // Write at the first free index, then advance the logical end.
        data[used++]=value;
    }
    // Save the last value, clear its slot and return it to the caller.
    T pop(){T value=data[--used];data[used]=T();return value;}
    void erase(int i){
        for(int j=i+1;j<used;++j)data[j-1]=data[j]; // Preserve relative order.
        // Remove the duplicate tail left after shifting the suffix left.
        pop();
    }
    void insert(int i,T value){
        push(value); // Grow before opening the gap.
        // Work backwards so shifting an element never overwrites its source.
        for(int j=used-1;j>i;--j)data[j]=data[j-1];
        // Place the incoming element in the newly opened slot.
        data[i]=value;
    }
};
template<class T> class Stack{
    // The last occupied array index is the top of the stack.
    Array<T> items;
public:
    int size()const{return items.size();}
    // Adding to the tail puts the item above every previous item.
    void push(T item){items.push(item);}
    T pop(){return items.pop();} // Last added is first removed.
};
template<class T> class Ring{
    // The wrapped queue owns this contiguous block.
    T* slots=nullptr;
    // Track the capacity, physical front and number of queued entries separately.
    int cap=0,front=0,count=0;
public:
    Ring()=default;
    Ring(const Ring&)=delete; // A commit takes ownership by swapping buffers.
    Ring& operator=(const Ring&)=delete;
    // Destroy the buffer, including strings belonging to queued operations.
    ~Ring(){delete[] slots;}
    int size()const{return count;}
    // Convert a logical offset from the front into a physical slot, wrapping as necessary.
    const T& get(int i)const{return slots[(front+i)%cap];}
    void swap(Ring& other){
        // Transfer the queue storage to the new owner.
        exchange(slots,other.slots);
        // Its capacity must travel with the storage.
        exchange(cap,other.cap);
        // Preserve which slot is first after wrap-around.
        exchange(front,other.front);
        // Preserve the number of readable items.
        exchange(count,other.count);
    }
    void push(const T& value){
        // A full ring must grow before another item can be written.
        if(count==cap){
            // Start at four slots and double on later growth.
            int next=cap?cap*2:4;
            // Allocate room for the old queue and future insertions.
            T* fresh=new T[next]();
            for(int i=0;i<count;++i)fresh[i]=get(i); // Copy FIFO order, including wrap-around.
            // All live entries now have copies in front-to-back order.
            delete[] slots;
            // Adopt the contiguous replacement buffer.
            slots=fresh;
            // Remember its larger capacity.
            cap=next;
            // The copied front now occupies slot zero.
            front=0;
        }
        // Write immediately after the last logical entry, wrapping at capacity.
        slots[(front+count)%cap]=value;
        // Count the new entry only after writing it.
        ++count;
    }
    T pop(){
        // Preserve the outgoing value before clearing its storage.
        T value=slots[front];
        slots[front]=T(); // Release strings/resources held by the old item.
        // Move the physical front one slot, wrapping to zero if necessary.
        front=(front+1)%cap;
        // One fewer entry remains in the ring.
        --count;
        // Give the caller the value that was at the front.
        return value;
    }
};
// Keep the low 32 bits of the specified multiplicative integer hash.
inline Word hashKey(ID id){return static_cast<Word>(id)*2654435761u;}
inline Word hashKey(const string& key){
    // Start the string hash with the FNV-1a offset basis.
    Word h=2166136261u;
    for(unsigned char byte:key){h^=byte;h*=16777619u;} // FNV-1a wraps at 32 bits.
    // Return the fingerprint accumulated across all bytes.
    return h;
}
inline Word secondHash(const string& key){
    // Start the second hash with the djb2 seed.
    Word h=5381u;
    // Mix in the next byte with the required multiply-by-33 recurrence.
    for(unsigned char byte:key)h=h*33u+byte;
    return h|1u; // The second step is always odd.
}
template<class K,class V> class Map{
    // Each collision-chain entry stores one key, its value and the next link.
    struct Entry{K key;V value;Entry* next;};
    // The outer array stores the first link of each bucket.
    Entry** buckets=nullptr;
    int cap=0,used=0;
    void append(Entry* e){
        // Point to the bucket's head pointer so the same insertion works for an empty chain.
        Entry** link=&buckets[hashKey(e->key)%cap];
        while(*link)link=&(*link)->next; // End insertion preserves chain order.
        // Replace the null tail link with the new entry.
        *link=e;
        // Mark it as the last link in this bucket.
        e->next=nullptr;
    }
    void grow(){
        // Keep the old bucket heads until every chain has moved.
        Entry** old=buckets;
        // Remember how many old chains to traverse.
        int oldCap=cap;
        // Allocate eight buckets initially, then double when the load threshold is exceeded.
        cap=cap?cap*2:8;
        // Value-initialization starts each new chain with a null head.
        buckets=new Entry*[cap]();
        // Visit every old bucket, including buckets containing multiple entries.
        for(int i=0;i<oldCap;++i){
            // Start at this bucket's first collision-chain entry.
            Entry* p=old[i];
            // Keep walking until the end of the old chain.
            while(p){
                Entry* next=p->next; // append will change this link.
                // Recompute the destination bucket using the new modulus.
                append(p);
                // Resume with the saved next entry from the old chain.
                p=next;
            }
        }
        // The entries have moved; release only the old array of heads.
        delete[] old;
    }
public:
    Map()=default;
    // Disable shallow copies of owning chain pointers.
    Map(const Map&)=delete;
    Map& operator=(const Map&)=delete;
    // Release every separately allocated entry before freeing the bucket array.
    ~Map(){
        for(int i=0;i<cap;++i){
            Entry* p=buckets[i];
            // Save the next link before deleting the current link.
            while(p){Entry* next=p->next;delete p;p=next;}
        }
        // Release the array of bucket heads after all chains are empty.
        delete[] buckets;
    }
    int size()const{return used;}
    V* find(const K& key)const{
        // A map that never allocated buckets cannot contain this key.
        if(!cap)return nullptr;
        // Hashing narrows the search to one collision chain.
        Entry* p=buckets[hashKey(key)%cap];
        // Follow the chain until the key matches or no entry remains.
        while(p&&p->key!=key)p=p->next;
        // Return a pointer to the stored value so callers can update it in place.
        return p?&p->value:nullptr;
    }
    void put(const K& key,const V& value){
        // Updating an existing key leaves the number of entries unchanged.
        if(V* old=find(key)){*old=value;return;}
        // Allocate the initial buckets on the first insertion.
        if(!cap)grow();
        // Append a separately owned entry for the new key.
        append(new Entry{key,value,nullptr});
        if(++used>cap-cap/4)grow(); // Exactly 75% is still allowed.
    }
    void erase(const K& key){
        if(!cap)return;
        // Keep a pointer to the link that currently points at the candidate.
        Entry** link=&buckets[hashKey(key)%cap];
        // Advance the link pointer until it owns the requested entry.
        while(*link&&(*link)->key!=key)link=&(*link)->next;
        if(*link){
            // Save the entry so it can be freed after unlinking.
            Entry* old=*link;
            // Connect its predecessor directly to its successor.
            *link=old->next;
            // Free the unlinked entry.
            delete old;
            // Reduce the number of distinct keys.
            --used;
        }
    }
    template<class F> void each(F visit)const{
        // Visit each stored key/value pair exactly once.
        for(int i=0;i<cap;++i)for(Entry* p=buckets[i];p;p=p->next)visit(p->key,p->value);
    }
};
template<class T,class Less> void stableSort(Array<T>& a,Less less){
    // Empty arrays and singletons are already sorted.
    if(a.size()<2)return;
    Array<T> buffer=a; // Reuse one scratch buffer for all merge passes.
    // Merge runs of length one, then two, then four, until one run remains.
    for(int width=1;width<a.size();width*=2){
        // Process the next adjacent pair of sorted runs.
        for(int base=0;base<a.size();base+=2*width){
            // Clip the first run at the end of the array.
            int mid=base+width<a.size()?base+width:a.size();
            // Clip the second run too, because the last pair may be incomplete.
            int end=mid+width<a.size()?mid+width:a.size();
            // Start one read cursor at the beginning of each run.
            int left=base,right=mid;
            // Fill this section of the output buffer from left to right.
            for(int out=base;out<end;++out){
                // Take from the right only when the left is exhausted or the right item strictly wins.
                if(right<end&&(left==mid||less(a[right],a[left])))buffer[out]=a[right++];
                else buffer[out]=a[left++]; // A tie takes the left item first.
            }
        }
        // Use this pass's merged runs as the input for the next pass.
        a.swap(buffer);
    }
}
inline bool alnumASCII(char c){
    // Recognize exactly the six ASCII bounds specified for tokens.
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9');
}
inline string lower(string s){
    // Change only uppercase English letters, leaving digits and punctuation untouched.
    for(char& c:s)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
    return s;
}
inline bool word(const string& s){
    // An empty string is never a whole-word argument.
    if(s.empty())return false;
    // Reject the first non-token character.
    for(char c:s)if(!alnumASCII(c))return false;
    return true;
}
// Count UTF-8 characters for the line limit; file properties still use the original byte length.
inline string::size_type characters(const string& value){
    string::size_type total=0;
    for(unsigned char byte:value)if((byte&0xc0u)!=0x80u)++total; // Continuation bytes belong to the preceding character.
    return total;
}
// File and folder names use a broader alphabet than search words.
inline bool validName(const string& s){
    // Enforce both the minimum and maximum name lengths.
    if(s.empty()||s.size()>32)return false;
    // Permit exactly the three punctuation characters allowed in names.
    for(char c:s)if(!alnumASCII(c)&&c!='.'&&c!='_'&&c!='-')return false;
    return true;
}
template<class F> void tokens(const string& s,F visit){
    // Accumulate one run of adjacent ASCII letters and digits here.
    string token;
    for(char c:s){
        // Extend the current token by one character.
        if(alnumASCII(c))token+=c;
        // A separator finishes the token; deliver it and start a new run.
        else if(!token.empty()){visit(lower(token));token.clear();}
    }
    if(!token.empty())visit(lower(token)); // Flush a word ending at the last byte.
}
inline string ext(const string& name){
    // Use the last dot so archive.tar.gz has extension .gz.
    auto dot=name.rfind('.');
    // Return the suffix including its dot, or an empty string for an extensionless name.
    return dot==string::npos?"":name.substr(dot);
}
inline ID number(const string& s){
    // Accumulate the unsigned decimal value one digit at a time.
    ID value=0;
    // Require at least one input digit.
    require(!s.empty(),"expected a non-negative integer");
    for(char c:s){
        // Reject signs, whitespace and nondecimal characters.
        require(c>='0'&&c<='9',"expected a non-negative integer");
        // Subtract the character code for zero to obtain the digit's numeric value.
        unsigned digit=static_cast<unsigned>(c-'0');
        // Check before multiplying so an overflowing argument cannot wrap into a valid ID.
        require(value<=(~ID(0)-digit)/10,"number is too large");
        // Shift the previous digits one decimal place and append the next digit.
        value=value*10+digit;
    }
    return value;
}
inline int small(const string& s){
    // Parse without narrowing, then check the destination range.
    ID n=number(s);
    // Keep array indexes and ordinary command counts within signed int range.
    require(n<=2147483647,"number is too large");
    return static_cast<int>(n);
}
inline string plural(ID n,const string& singular,const string& many){
    // Select singular only for one, then attach the decimal count.
    return num(n)+" "+(n==1?singular:many);
}
#endif
