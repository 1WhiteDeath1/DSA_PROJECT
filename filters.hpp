#ifndef PAPERTRAIL_FILTERS_HPP
#define PAPERTRAIL_FILTERS_HPP
#include "core.hpp"
class Filter{
    // Own the bytes containing either packed bits or individual counters.
    Array<unsigned char> data;
    // Store the number of positions and the number of probes per token.
    int m,k;
    // Choose between the plain membership filter and removable blocklist counters.
    bool counting;
public:
    // The default plain filter uses 32,768 bits, or 4 KiB.
    explicit Filter(int positions=32768,int hashes=3,bool counts=false):m(positions),k(hashes),counting(counts){
        // Round the packed-byte count up so a partial last byte is addressable.
        int bytes=counts?m:(m/8+(m%8!=0));
        for(int i=0;i<bytes;++i)data.push(0); // Plain filters pack eight bits per byte.
    }
    // A zero change asks about membership, positive adds and negative removes.
    bool probe(const string& key,int change=0){
        // Compute the two base hashes once per word.
        ID h1=hashKey(key),h2=secondHash(key);
        // Examine one position for each required hash function.
        for(int i=0;i<k;++i){
            // Widen before multiplying and adding, then reduce modulo the filter size.
            int p=static_cast<int>((h1+static_cast<ID>(i)*h2)%static_cast<ID>(m));
            if(counting){
                // Refer directly to the selected four-bit-range counter.
                unsigned char& counter=data[p];
                // Increment unless this counter already holds the maximum 15.
                if(change>0&&counter<15)++counter;
                if(change<0&&counter&&counter<15)--counter; // Saturated counters remain sticky.
                // A zero counter proves the word is absent.
                if(!change&&!counter)return false;
            }else{
                // Select the bit at the offset within this byte.
                unsigned char mask=static_cast<unsigned char>(1u<<(p%8));
                // Bitwise OR sets that bit without clearing neighbouring bits.
                if(change>0)data[p/8]|=mask;
                // Reject as soon as any required bit is clear.
                else if(!(data[p/8]&mask))return false;
            }
        }
        // All positions passed, so membership is possible.
        return true;
    }
    int saturated()const{
        int total=0;
        // Count positions that have reached their sticky maximum.
        for(int i=0;i<data.size();++i)if(data[i]==15)++total;
        return total;
    }
    void check()const{
        // An invalid counter value signals a broken invariant.
        if(counting)for(int i=0;i<data.size();++i)invariant(data[i]<=15,"block-counter",num(i));
    }
};
class Blocklist{
    // This exact set decides whether a possible Bloom hit is really blocked.
    Map<string,bool> exact;
    // Use the specified default of 1,024 counters and three probes.
    Filter filter{1024,3,true};
    // Count edit-token checks that never needed the exact table.
    ID avoided=0;
public:
    void change(string s,bool add,std::ostream& out){
        // Validate the input before changing either structure.
        require(word(s),"a blocked word may contain only letters and digits");
        // All spellings of a word share one lowercase key.
        s=lower(s);
        // Determine actual membership in the exact set.
        bool present=exact.find(s)!=nullptr;
        // Reject a duplicate block or a removal of an absent word.
        require(add?!present:present,s+(add?" is already blocked":" is not blocked"));
        // Update authoritative membership before changing the filter counters.
        if(add)exact.put(s,true);else exact.erase(s);
        // Increment or decrement every position selected by this word.
        filter.probe(s,add?1:-1);
        // Print the normalized word that changed.
        out<<(add?"blocked ":"unblocked ")<<s<<"\n";
    }
    bool has(const string& key)const{return exact.find(key)!=nullptr;}
    bool scan(const string& text,int line,std::ostream* warnings,bool record){
        // Accumulate whether at least one token in this line is blocked.
        bool hit=false;
        // Process repeated words as separate tokens in encounter order.
        tokens(text,[&](const string& key){
            // A negative filter probe avoids a hash-table lookup entirely.
            if(!filter.probe(key)){if(record)++avoided;return;}
            // A positive filter result may still be a false positive.
            if(!has(key))return;
            // Remember that this line contributes one to the blocked-line count.
            hit=true;
            // Print one warning for each matched token when called from an edit.
            if(warnings)*warnings<<"warning: line "<<line<<" contains blocked word \""<<key<<"\"\n";
        });
        // Return the line-level answer independently of how many tokens matched.
        return hit;
    }
    void print(std::ostream& out)const{
        // Copy keys to a sortable array because hash bucket order is not alphabetical.
        Array<string> words;
        // Enumerate the authoritative words once.
        exact.each([&](const string& key,bool){words.push(key);});
        // Use the handwritten stable sort for lexicographic order.
        stableSort(words,[](const string& a,const string& b){return a<b;});
        // Print one blocked word per line.
        for(int i=0;i<words.size();++i)out<<words[i]<<"\n";
        // Finish with the cumulative count of avoided edit lookups.
        out<<"exact lookups avoided: "<<avoided<<"\n";
    }
    void check(){
        // Check the legal numeric range of every counting-filter position.
        filter.check();
        // A negative for any actually blocked word would be a false negative.
        exact.each([&](const string& key,bool yes){invariant(yes&&filter.probe(key),"block-filter",key);});
    }
};
// Range reduction and a Taylor series evaluate 1-exp(-x) with no math header.
// Working directly with the difference retains precision for small positive x.
inline double occupied(double x){
    // Remember how many times the exponent has been halved.
    int halves=0;
    // Reduce to a range where the alternating series converges quickly.
    while(x>0.5){x*=0.5;++halves;}
    // Start the series for 1-exp(-x) with its linear term.
    double term=x,sum=x;
    // Obtain each next term from the previous one without computing factorials.
    for(int i=2;i<=23;++i){term*=-x/i;sum+=term;}
    while(halves--){sum=sum*(2.0-sum);} // 1-e^(-2x) from 1-e^(-x).
    // Return the probability that a selected position is occupied.
    return sum;
}
inline double power(double base,int exponent){
    // Begin integer exponentiation with the multiplicative identity.
    double result=1;
    while(exponent){
        // An odd exponent contributes one copy of the current power.
        if(exponent%2)result*=base;
        // Squaring produces the power for the next binary digit.
        base*=base;
        // Remove the binary digit just processed.
        exponent/=2;
    }
    return result;
}
inline string percent2(double probability){
    // Round to the nearest hundredth of a percent before formatting.
    int units=static_cast<int>(probability*10000.0+0.5);
    // Format exactly two decimal digits, including a leading zero when necessary.
    return num(units/100)+"."+(units%100<10?"0":"")+num(units%100)+"%";
}
inline void experiment(bool counting,int m,int k,int n,std::ostream& out){
    // A zero-sized filter or zero hash count has no defined probing scheme.
    require(m>0&&k>0,"filter size and hash count must be positive");
    // Construct the requested plain or counting filter for this experiment alone.
    Filter filter(m,k,counting);
    // Insert exactly w0 through w(n-1).
    for(int i=0;i<n;++i)filter.probe("w"+num(i),1);
    // Count only queries that incorrectly look present.
    int hits=0;
    // Every x-prefixed query is distinct from all inserted w-prefixed words.
    for(int i=0;i<10000;++i)if(filter.probe("x"+num(i)))++hits;
    // Compute the theoretical false-positive probability with a floating-point exponent argument.
    double formula=power(occupied(static_cast<double>(k)*n/m),k);
    // Print the parameters so the experiment can be reproduced.
    out<<"fptest "<<(counting?"counting":"bloom")<<" m="<<m<<" k="<<k<<" n="<<n<<"\n";
    // Show the theoretical rate beside the formula used to obtain it.
    out<<"formula : "<<percent2(formula)<<"    (1 - e^(-kn/m))^k\n";
    // Report the observed percentage and its original numerator and denominator.
    out<<"measured : "<<percent2(hits/10000.0)<<"    ("<<hits<<" of 10000 queries answered \"probably present\")\n";
    // The counting experiment additionally exposes counter saturation.
    if(counting)out<<"saturated counters: "<<filter.saturated()<<"\n";
}
template<class T,class Less> class BoundedHeap{
    // Store the complete binary tree breadth-first in the dynamic array.
    Array<T> items;
    // The heap never retains more than the requested number of pairs.
    int limit;
    Less less; // True when the left entry is less valuable.
    void down(int i){
        // Only nodes before the halfway point can have a left child.
        while(i<items.size()/2){
            // Start with the left child at index 2i+1.
            int child=2*i+1;
            // Choose the less valuable child when both children exist.
            if(child+1<items.size()&&less(items[child+1],items[child]))++child;
            // Stop when the root of this subtree is already its least valuable element.
            if(!less(items[child],items[i]))break;
            // Move the smaller child upward to restore heap order.
            exchange(items[i],items[child]);
            // Continue down from the displaced element.
            i=child;
        }
    }
public:
    explicit BoundedHeap(int n):limit(n){}
    int size()const{return items.size();}
    void offer(T value){
        // At full capacity, compare the candidate only with the worst retained item.
        if(items.size()==limit){
            // Replace a strictly worse root and restore the heap downward.
            if(less(items[0],value)){items[0]=value;down(0);}
            return;
        }
        // In a partially filled heap append a new leaf.
        items.push(value);
        // Begin sifting from the appended leaf's array index.
        int i=items.size()-1;
        // Move up while the child should appear before its parent.
        while(i&&less(items[i],items[(i-1)/2])){
            // Swap the out-of-order pair.
            exchange(items[i],items[(i-1)/2]);
            // The previous parent index is the element's new index.
            i=(i-1)/2;
        }
    }
    T pop(){
        // Preserve the minimum value for the return.
        T result=items[0];
        // Remove the last leaf to close the gap at the root.
        T tail=items.pop();
        // If entries remain, install the tail at the root and sift downward.
        if(items.size()){items[0]=tail;down(0);}
        // Return the former root to the report builder.
        return result;
    }
};
#endif
