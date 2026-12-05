#ifndef PAPERTRAIL_INDEX_HPP
#define PAPERTRAIL_INDEX_HPP
#include "core.hpp"
// A posting identifies a document and a stable line, independently of its current rank.
struct Posting{ID file=0,line=0;};
// Compare FileID first and use LineID only within the same file.
inline bool before(Posting a,Posting b){return a.file<b.file||(a.file==b.file&&a.line<b.line);}
inline int postingSlot(const Array<Posting>& list,Posting p){
    // Search a half-open interval so insertion at the end is legal.
    int lo=0,hi=list.size();
    while(lo<hi){
        // Choose the middle index without adding both endpoints together.
        int mid=lo+(hi-lo)/2;
        // Discard the half that cannot contain the first posting greater than or equal to p.
        if(before(list[mid],p))lo=mid+1;else hi=mid;
    }
    // The final lower bound is also the correct insertion position.
    return lo;
}
inline void post(Array<Posting>& list,Posting p,bool add){
    // Locate this pair using the posting list's permanent sort order.
    int i=postingSlot(list,p);
    // At the lower bound, equality holds when neither pair precedes the other.
    bool found=i<list.size()&&!before(p,list[i]);
    // Insert only the first occurrence of a word on this line.
    if(add&&!found)list.insert(i,p);
    // Delete only a posting that actually exists.
    if(!add&&found)list.erase(i);
}
class Index{
    static const int order=3; // Minimum permitted order also forces splits during fuzzing.
    struct Node{
        // Leaves own posting lists; internal nodes route searches.
        bool leaf;
        int n=0; // Number of tokens in a leaf, number of children in an internal node.
        string keys[order]; // Internal key i separates child i from child i+1.
        string low; // Cached subtree minimum makes separator repair constant per level.
        // Each occupied leaf key has its own ordered list.
        Array<Posting> lists[order];
        // One spare child slot allows a temporary overflow before splitting.
        Node* child[order+1]={};
        // Range scans advance to this next leaf without returning to the root.
        Node* next=nullptr;
        explicit Node(bool isLeaf):leaf(isLeaf){}
    };
    // Start with an empty leaf, which is a valid root.
    Node* root=new Node(true);
    static void fix(Node* n){
        // A leaf's smallest key is its first occupied slot.
        if(n->leaf){n->low=n->n?n->keys[0]:"";return;}
        // An internal node inherits the minimum of its leftmost subtree.
        n->low=n->child[0]->low;
        // Each separator is the smallest key reachable through the child on its right.
        for(int i=1;i<n->n;++i)n->keys[i-1]=n->child[i]->low;
    }
    static int branch(Node* n,const string& key){
        // Start at the leftmost child.
        int i=0;
        // Equality belongs to the right side of a separator.
        while(i+1<n->n&&key>=n->keys[i])++i;
        // Return the index of the only subtree that can contain the token.
        return i;
    }
    static int lowerBound(Node* n,const string& key){
        int i=0;
        // Stop at the first key at least as large as the requested word.
        while(i<n->n&&n->keys[i]<key)++i;
        // Returning the leaf size means all stored tokens are smaller.
        return i;
    }
    static void moveSlot(Node* dst,int i,Node* src,int j){
        // Moving a leaf slot transfers its token and its posting buffer.
        if(src->leaf){
            // Copy the token into its new sorted position.
            dst->keys[i]=src->keys[j];
            dst->lists[i].swap(src->lists[j]); // Shift buffers without copying all postings.
        // An internal slot holds a subtree pointer instead of a posting list.
        }else dst->child[i]=src->child[j];
    }
    static void gap(Node* n,int i){
        // Move slots backwards so destinations do not overwrite unread sources.
        for(int j=n->n;j>i;--j)moveSlot(n,j,n,j-1);
        // Count the gap as a new slot that the caller will immediately fill.
        ++n->n;
    }
    static void closeGap(Node* n,int i){
        // Shift following entries left while preserving key order.
        for(int j=i+1;j<n->n;++j)moveSlot(n,j-1,n,j);
        // Exclude the final vacated slot from future searches.
        --n->n;
        // An erased first key can change the subtree minimum.
        fix(n);
    }
    static Node* add(Node* n,const string& key,Posting p){
        if(n->leaf){
            // Locate the existing token or the exact place to insert it.
            int i=lowerBound(n,key);
            // Open a slot only when the token is new to this leaf.
            if(i==n->n||n->keys[i]!=key){gap(n,i);n->keys[i]=key;}
            // Add the document/line pair to the correct posting list.
            post(n->lists[i],p,true);
        }else{
            // Choose a child using the current separators.
            int i=branch(n,key);
            // A child split returns the new right sibling to its parent.
            Node* sibling=add(n->child[i],key,p);
            // Place that sibling immediately after the child that split.
            if(sibling){gap(n,i+1);n->child[i+1]=sibling;}
        }
        // Refresh separator keys before checking for overflow.
        fix(n);
        // Leaves are limited by key count; internal nodes are limited by child count.
        int maximum=n->leaf?order-1:order;
        // A node within its capacity has no sibling to propagate upwards.
        if(n->n<=maximum)return nullptr;
        // A leaf splits into leaves, and an internal node into internal nodes.
        Node* right=new Node(n->leaf);
        // Use the prescribed one/two leaf split or two/two internal split for order three.
        int cut=n->n/2;
        // Transfer the upper half while retaining sorted order.
        for(int i=cut;i<n->n;++i)moveSlot(right,right->n++,n,i);
        // The original node keeps only the lower half.
        n->n=cut;
        // Splice the new leaf between the original leaf and its former successor.
        if(n->leaf){right->next=n->next;n->next=right;}
        // Refresh the left node's minimum and separators.
        fix(n);
        // Give the parent the correct minimum for the new right subtree.
        fix(right);
        return right; // Caller installs the new separator or grows the root.
    }
    static void repair(Node* parent,int i){
        // Inspect the child affected by deletion.
        Node* n=parent->child[i];
        // A nonroot order-three leaf needs one token, an internal node two children.
        int minimum=n->leaf?1:2;
        // Stop as soon as the child still has sufficient occupancy.
        if(n->n>=minimum)return;
        // Find the nearest left sibling in the same parent if it exists.
        Node* left=i?parent->child[i-1]:nullptr;
        // Find the corresponding right sibling.
        Node* right=i+1<parent->n?parent->child[i+1]:nullptr;
        // Prefer borrowing the largest slot of a left sibling that has a spare.
        if(left&&left->n>minimum){
            // Make space at the front because the borrowed slot precedes every local key.
            gap(n,0);
            // Move the donor's last slot and reduce the donor count.
            moveSlot(n,0,left,--left->n);
            // Repair the donor's internal separators after the transfer.
            fix(left);
            // Repair the recipient's new minimum.
            fix(n);
        // Otherwise try the smallest slot of the right sibling.
        }else if(right&&right->n>minimum){
            // Append it because every right-sibling key follows this node's keys.
            moveSlot(n,n->n++,right,0);
            // Shift the donor's remaining slots back to the front.
            closeGap(right,0);
            // Refresh the enlarged child's metadata.
            fix(n);
        }else{
            // Keep the left of the two merging nodes as the destination.
            Node* dst=left?left:n;
            // The other node will be absorbed and released.
            Node* src=left?n:right;
            // Transfer all occupied slots into their sorted positions at the destination's end.
            for(int j=0;j<src->n;++j)moveSlot(dst,dst->n++,src,j);
            // Bypass the absorbed leaf in the range-scan links.
            if(dst->leaf)dst->next=src->next;
            // Refresh the surviving node after combining the slots.
            fix(dst);
            // Remove the parent's link to the absorbed sibling; underflow may propagate upwards.
            closeGap(parent,left?i:i+1);
            delete src; // Its children or posting buffers now belong to dst.
        }
    }
    static void remove(Node* n,const string& key,Posting p){
        if(n->leaf){
            // Find the token whose document/line pair is being removed.
            int i=lowerBound(n,key);
            // An absent token requires no change.
            if(i<n->n&&n->keys[i]==key){
                // Remove only this pair; other documents may still use the word.
                post(n->lists[i],p,false);
                // Delete the key itself when the last posting disappears.
                if(!n->lists[i].size())closeGap(n,i);
            }
        }else{
            // Choose the only child that could contain the word.
            int i=branch(n,key);
            // Perform the deletion in that subtree first.
            remove(n->child[i],key,p);
            // Repair child underflow before unwinding to the next ancestor.
            repair(n,i);
        }
        // Propagate any new minimum token or separator.
        fix(n);
    }
    static void destroy(Node* n){
        // Follow owned child pointers only; leaf links are non-owning.
        if(!n->leaf)for(int i=0;i<n->n;++i)destroy(n->child[i]);
        // Free the node after its descendants.
        delete n;
    }
    static void verify(Node* n,bool top,int depth,int& leafDepth,Node*& last){
        // Calculate the occupancy rule appropriate to this level and root status.
        int minimum=top?(n->leaf?0:2):(n->leaf?1:2);
        // Detect both underfull and overflowing nodes.
        invariant(n->n>=minimum&&n->n<=(n->leaf?order-1:order),"bplus-fill",n->low);
        if(n->leaf){
            // Check the linked-list successor against the independent recursive traversal.
            invariant(!last||(last->next==n&&last->keys[last->n-1]<n->low),"bplus-leaf-links",n->low);
            // The first leaf establishes the depth all other leaves must share.
            if(leafDepth<0)leafDepth=depth;
            // Check uniform depth and the cached smallest key together.
            invariant(depth==leafDepth&&(!n->n||n->low==n->keys[0]),"bplus-leaf-depth",n->low);
            for(int i=0;i<n->n;++i){
                // Require strictly ordered keys and at least one posting for each.
                invariant((!i||n->keys[i-1]<n->keys[i])&&n->lists[i].size(),"bplus-key",n->keys[i]);
                for(int j=1;j<n->lists[i].size();++j)
                    // A strict increase rejects duplicates as well as out-of-order pairs.
                    invariant(before(n->lists[i][j-1],n->lists[i][j]),"posting-order",n->keys[i]);
            }
            // Remember this leaf when verifying the next one.
            last=n;
        }else{
            // Compare the internal node's minimum against its leftmost child.
            invariant(n->low==n->child[0]->low,"bplus-minimum",n->low);
            for(int i=0;i<n->n;++i){
                // Verify every separator against its actual right subtree.
                if(i)invariant(n->keys[i-1]==n->child[i]->low,"bplus-separator",n->low);
                // Recurse in child order so the leaf-chain check has an independent reference.
                verify(n->child[i],false,depth+1,leafDepth,last);
            }
        }
    }
public:
    // Release the entire index at shutdown.
    ~Index(){destroy(root);}
    void update(const string& key,Posting p,bool adding){
        if(adding){
            // Insertion may split the old root just like any other node.
            Node* right=add(root,key,p);
            if(right){
                // Allocate a new internal root one level above the split.
                Node* fresh=new Node(false);
                // Install the two sibling subtrees as its first children.
                fresh->n=2;fresh->child[0]=root;fresh->child[1]=right;
                // Derive the separating key from the right subtree.
                fix(fresh);
                // Publish the new root for subsequent operations.
                root=fresh;
            }
        }else{
            // Delete the requested posting and repair the path.
            remove(root,key,p);
            // A one-child internal root no longer separates any subtrees.
            if(!root->leaf&&root->n==1){
                Node* old=root;
                // Promote its only surviving child.
                root=old->child[0];
                // Free the redundant level without freeing the promoted subtree.
                delete old;
            }
        }
    }
    template<class F> void scan(const string& term,bool prefix,F visit)const{
        Node* n=root;
        // Descend once to the leaf that could contain the lower bound.
        while(!n->leaf)n=n->child[branch(n,term)];
        // Start partway through that leaf if earlier tokens precede the search term.
        int i=lowerBound(n,term);
        while(n){
            for(;i<n->n;++i){
                // Read the next token in global sorted order.
                const string& key=n->keys[i];
                // Stop at the first token outside the exact or prefix range.
                if(prefix?key.compare(0,term.size(),term)!=0:key!=term)return;
                // Hand the full posting list to the search or checking operation.
                visit(key,n->lists[i]);
                // An exact query cannot need a second leaf or key.
                if(!prefix)return;
            }
            // Follow the horizontal leaf link to continue a prefix query.
            n=n->next;
            // Start from the first token of the new leaf.
            i=0;
        }
    }
    void purge(ID file){
        // Collect token names before deletion starts changing tree shape.
        Array<string> keys;
        // Keep the matching document/line pairs at corresponding array indexes.
        Array<Posting> rows;
        // The empty prefix scans every leaf in order.
        scan("",true,[&](const string& key,const Array<Posting>& list){
            // Save only the postings owned by the permanently deleted file.
            for(int i=0;i<list.size();++i)if(list[i].file==file){keys.push(key);rows.push(list[i]);}
        });
        for(int i=0;i<keys.size();++i)update(keys[i],rows[i],false); // Safe after the leaf scan ends.
    }
    void check()const{
        // The recursive traversal has not yet visited any leaf.
        Node* last=nullptr;
        // A negative depth means no reference leaf depth has been recorded.
        int d=-1;
        // Check occupancy, ordering, separators and horizontal links from the root.
        verify(root,true,0,d,last);
        // Ensure the last leaf really terminates the linked list.
        invariant(last&&!last->next,"bplus-last-leaf","unexpected successor");
    }
};
#endif
