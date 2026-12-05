#ifndef PAPERTRAIL_TEXT_HPP
#define PAPERTRAIL_TEXT_HPP
#include "core.hpp"
// One node represents one whole line in the document's in-order sequence.
struct Line{
    // This ID survives edits, rotations and forks.
    ID id;
    // Keep the displayed content and the author who last changed it.
    string text,author;
    // The left subtree contains preceding lines.
    Line* left=nullptr;
    // The right subtree contains following lines.
    Line* right=nullptr;
    // The upward link allows rank calculation without starting again at the root.
    Line* parent=nullptr;
    // A new, unattached leaf has height one and contains one line.
    int height=1,size=1;
    // Copy the stable ID, input text and author into the new node.
    Line(ID key,const string& value,const string& writer):id(key),text(value),author(writer){}
};
// The height of a missing subtree is zero.
inline int height(Line* n){return n?n->height:0;}
// An empty subtree contributes zero lines to a rank calculation.
inline int count(Line* n){return n?n->size:0;}
inline void refresh(Line* n){
    // Read both child heights after a recursive change or rotation.
    int a=height(n->left),b=height(n->right);
    // The taller child determines how far the deepest leaf is below this node.
    n->height=1+(a>b?a:b);
    // Count this line and every line in both child subtrees.
    n->size=1+count(n->left)+count(n->right);
    // Repair the upward link from the left child, if present.
    if(n->left)n->left->parent=n;
    // Repair the upward link from the right child too.
    if(n->right)n->right->parent=n;
}
inline Line* rotate(Line* n,bool left){
    // Promote the right child for a left rotation, or the left child for a right rotation.
    Line* top=left?n->right:n->left;
    top->parent=n->parent; // The promoted child inherits the old attachment point.
    // Transfer the middle subtree and place the old root on the promoted node's left.
    if(left){n->right=top->left;top->left=n;}
    // Mirror those pointer changes for a right rotation.
    else{n->left=top->right;top->right=n;}
    refresh(n); // Fix the demoted node before the promoted one uses its height.
    // Recalculate the promoted node after its child has been refreshed.
    refresh(top);
    // Return the subtree root that the caller must attach to its parent.
    return top;
}
inline Line* balance(Line* n){
    // Recompute metadata before deciding which rotation is needed.
    refresh(n);
    // A difference above one on the left violates AVL balance.
    if(height(n->left)>height(n->right)+1){
        // In the left-right case, straighten the heavy child's inner bend first.
        if(height(n->left->right)>height(n->left->left))n->left=rotate(n->left,true);
        // Rotate right to bring the left-heavy subtree back into balance.
        return rotate(n,false);
    }
    // Test the symmetric right-heavy case.
    if(height(n->right)>height(n->left)+1){
        // In a right-left shape, rotate the right child before rotating its parent.
        if(height(n->right->left)>height(n->right->right))n->right=rotate(n->right,false);
        // Promote the right child with a left rotation.
        return rotate(n,true);
    }
    // No rotation was needed; the refreshed root stays in place.
    return n;
}
// These three operations are the complete vocabulary of a document commit.
enum Kind{InsertLine,DeleteLine,EditLine};
struct Op{
    Kind kind=InsertLine;
    ID id=0,prev=0; // prev is the stable ID above an insertion or deletion.
    string oldText,newText,oldAuthor,author; // Keep both versions for exact undo.
};
class Text{
    Line* root=nullptr;
    // Map stable IDs straight to node addresses; rotations preserve those addresses.
    Map<ID,Line*> byID;
    static Line* insertAt(Line* n,int pos,Line* fresh){
        // An empty subtree is the final insertion position.
        if(!n)return fresh;
        // The left subtree size tells us this node's local line number.
        int rank=count(n->left)+1;
        // A position at or before this line belongs on the left.
        if(pos<=rank)n->left=insertAt(n->left,pos,fresh);
        // Skip the left subtree and this node when descending right.
        else n->right=insertAt(n->right,pos-rank,fresh);
        // Rebalance while unwinding and return the possibly changed subtree root.
        return balance(n);
    }
    static Line* detachFirst(Line* n,Line*& first){
        if(!n->left){first=n;return n->right;} // Move the actual node to preserve its map entry.
        // Find the successor by repeatedly following left children.
        n->left=detachFirst(n->left,first);
        // Repair each ancestor after detaching the successor.
        return balance(n);
    }
    static Line* eraseAt(Line* n,int pos){
        // Translate the current node into a one-based position within this subtree.
        int rank=count(n->left)+1;
        // The requested line lies somewhere in the left subtree.
        if(pos<rank)n->left=eraseAt(n->left,pos);
        // Translate the position to the right subtree's numbering.
        else if(pos>rank)n->right=eraseAt(n->right,pos-rank);
        else{
            // Save the left subtree before freeing the node.
            Line* left=n->left;
            // Save its right subtree as well.
            Line* right=n->right;
            // Free precisely the node whose ID has been removed from the map.
            delete n;
            // With no right child the left subtree is already the replacement.
            if(!right)return left;
            // Likewise, a single right child can replace the deleted node directly.
            if(!left)return right;
            // Detach the first line to the right and make it the replacement node.
            right=detachFirst(right,n);
            // Reconnect the preceding lines under the successor.
            n->left=left;
            // Reconnect the remaining following lines under the successor.
            n->right=right;
        }
        // Fix heights, sizes and parent pointers on the way back up.
        return balance(n);
    }
    static void destroy(Line* n){
        // Delete children before their parent so every pointer is still readable when needed.
        if(n){destroy(n->left);destroy(n->right);delete n;}
    }
    template<class F> static void walk(Line* n,F& visit){
        // Visit left subtree, node, then right subtree to read document order.
        if(n){walk(n->left,visit);visit(n);walk(n->right,visit);}
    }
    void verify(Line* n,Line* parent,const string& name)const{
        // Empty children need no metadata checks.
        if(!n)return;
        // Name the document and LineID in any diagnostic.
        string detail=name+", node L"+num(n->id);
        // Verify the upward pointer agrees with the downward edge used to arrive here.
        invariant(n->parent==parent,"avl-parent",detail);
        // Calculate the balance factor from the two child heights.
        int diff=height(n->left)-height(n->right);
        // Accept exactly the three legal AVL balance factors.
        invariant(diff>=-1&&diff<=1,"avl-balance",detail+", balance factor "+std::to_string(diff));
        int a=height(n->left),b=height(n->right);
        // Independently recompute both metadata values and compare against the stored values.
        invariant(n->height==1+(a>b?a:b)&&n->size==1+count(n->left)+count(n->right),"avl-metadata",detail);
        // Ensure ID lookup returns this exact node.
        invariant(find(n->id)==n,"line-map",detail);
        // Apply the same checks to the preceding lines.
        verify(n->left,n,name);
        // Apply them to the following lines as well.
        verify(n->right,n,name);
    }
public:
    // Release every line when the document or temporary replay is destroyed.
    ~Text(){destroy(root);}
    // The root's cached subtree count is the entire document size.
    int size()const{return count(root);}
    // Expected constant-time lookup uses the document's own ID table.
    Line* find(ID id)const{auto p=byID.find(id);return p?*p:nullptr;}
    // Apply the caller's visitor to each line in document order.
    template<class F> void each(F visit)const{walk(root,visit);}
    Line* select(int pos)const{
        // Begin rank selection at the root of the whole document.
        Line* n=root;
        while(n){
            // Get this node's line number relative to the remaining subtree.
            int rank=count(n->left)+1;
            // Return immediately if the requested line is here.
            if(pos==rank)return n;
            // Smaller positions are entirely in the left subtree.
            if(pos<rank)n=n->left;
            // For the right subtree, subtract the lines already skipped.
            else{pos-=rank;n=n->right;}
        }
        // No node had the requested position.
        return nullptr;
    }
    static int rank(Line* n){
        // Start with this node's rank inside its own subtree.
        int pos=1+count(n->left);
        // Ascend to account for preceding lines outside that subtree.
        while(n->parent){
            // Coming from the right skips the parent and all lines in its left subtree.
            if(n==n->parent->right)pos+=1+count(n->parent->left);
            // Move up one level and repeat.
            n=n->parent;
        }
        // The accumulated value is the one-based document line number.
        return pos;
    }
    void insert(int pos,ID id,const string& text,const string& author){
        // Give the new line one stable heap address.
        Line* node=new Line(id,text,author);
        // Register it by ID so later operations can find it after rotations.
        byID.put(id,node);
        // Insert by position and adopt the returned root after rebalancing.
        root=insertAt(root,pos,node);
        // A root has no parent.
        root->parent=nullptr;
    }
    void apply(const Op& op,bool undo=false){
        // Undoing a deletion reinserts the original line.
        bool add=undo?op.kind==DeleteLine:op.kind==InsertLine;
        // Undoing an insertion removes the newly created line.
        bool del=undo?op.kind==InsertLine:op.kind==DeleteLine;
        if(add){
            // Find the previous line by its stable ID, even when its rank has changed.
            Line* anchor=find(op.prev);
            // Only the special top-of-document anchor may legitimately be absent.
            invariant(!op.prev||anchor,"replay-anchor","L"+num(op.prev));
            // Insert after the anchor using old data for undo and new data for replay.
            insert(anchor?rank(anchor)+1:1,op.id,undo?op.oldText:op.newText,undo?op.oldAuthor:op.author);
            return;
        }
        // Locate an edit or deletion through the ID table.
        Line* n=find(op.id);
        // Stored operations must refer to a line present at that replay step.
        invariant(n!=nullptr,"replay-line","L"+num(op.id));
        if(del){
            // Capture its rank while its parent links are still valid.
            int pos=rank(n);
            // Remove the ID entry before freeing the tree node.
            byID.erase(op.id);
            // Remove the node and adopt the balanced replacement root.
            root=eraseAt(root,pos);
            // Clear the new root's parent unless the document became empty.
            if(root)root->parent=nullptr;
        }else{
            // Choose the original or replacement text according to replay direction.
            n->text=undo?op.oldText:op.newText;
            // Restore or replace authorship together with the text.
            n->author=undo?op.oldAuthor:op.author;
        }
    }
    void check(const string& name)const{
        // Begin the recursive check at a root with no parent.
        verify(root,nullptr,name);
        // Equal sizes plus the per-node lookup check rule out extra map entries.
        invariant(byID.size()==size(),"line-map-size",name);
    }
};
#endif
