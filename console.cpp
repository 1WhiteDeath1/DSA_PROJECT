#include "engine.hpp"
#include <fstream> // Opens read-only scripts and the required fuzzer transcript.
namespace{
// Recognize horizontal whitespace and either kind of line ending.
bool space(char c){return c==' '||c=='\t'||c=='\r'||c=='\n';}
Array<Arg> split(const string& line){
    // Accumulate the arguments for one command only.
    Array<Arg> args;
    // Advance a single cursor through the input line.
    for(string::size_type i=0;i<line.size();){
        // Skip whitespace between arguments without creating empty arguments.
        if(space(line[i])){++i;continue;}
        // Start a fresh token with an empty value and an unquoted flag.
        Arg arg;
        // A double quote begins a quoted argument, including a possible empty line.
        if(line[i]=='"'){
            // Remember the quotes so the edit parser can enforce its text syntax.
            arg.quoted=true;
            // Skip the opening delimiter.
            ++i;
            // Within quotes, spaces belong to the line text.
            while(i<line.size()&&line[i]!='"'){
                // Consume a backslash only when it escapes a literal quote.
                if(line[i]=='\\'&&i+1<line.size()&&line[i+1]=='"')++i;
                // Copy the resulting character and advance the input cursor.
                arg.value+=line[i++];
            }
            // Reject an unfinished quote before any command has run.
            require(i<line.size(),"text must be inside double quotes");
            // Consume the closing delimiter.
            ++i;
            // Require quoted arguments to end at whitespace or end of input.
            require(i==line.size()||space(line[i]),"text must be inside double quotes");
        }else{
            // Outside quotes, collect characters up to the next whitespace.
            while(i<line.size()&&!space(line[i]))arg.value+=line[i++];
        }
        // Append this complete token to the parsed argument list.
        args.push(arg);
    }
    // Return the values together with their original quoting information.
    return args;
}
// Describe one command's accepted argument range and printed usage.
struct Command{const char* name;int least,most;const char* syntax;};
// The command vocabulary is centralized so unknown commands and usage errors agree.
const Command table[]={
    // Register navigation and optional listing sort arguments.
    {"pwd",0,0,"pwd"},{"cd",1,1,"cd <path>"},{"ls",0,2,"ls [name|modified|size|ext] [asc|desc]"},
    // Register folder creation, document creation and document opening.
    {"mkdir",1,1,"mkdir <name>"},{"new",1,1,"new <name>"},{"open",1,1,"open <name>"},
    // Register file metadata and star operations.
    {"star",1,1,"star <name>"},{"unstar",1,1,"unstar <name>"},{"props",1,1,"props <name>"},
    // Register recycle-bin commands and their argument counts.
    {"rm",1,1,"rm <name>"},{"bin",0,0,"bin"},{"restore",1,1,"restore <n>"},{"emptybin",0,0,"emptybin"},
    // Register editing, display and per-author counting.
    {"as",2,5,"as <author> <operation>"},{"show",0,0,"show"},{"authors",0,0,"authors"},
    // Register staging and first-parent history commands.
    {"save",0,0,"save"},{"discard",0,0,"discard"},{"log",0,0,"log"},{"view",1,1,"view <commit>"},
    // Register branching and common ancestry as separate commands.
    {"fork",2,2,"fork <doc> <new-name>"},{"common",2,2,"common <doc1> <doc2>"},
    // Register global search and reverse link lookup.
    {"search",1,1,"search <word> or search <prefix>*"},{"backlinks",0,0,"backlinks"},
    // Register breadth-first reachability and the two whole-graph queries.
    {"related",1,1,"related <h>"},{"broken",0,0,"broken"},{"orphans",0,0,"orphans"},
    // Register ranked similarity and editable blocklist operations.
    {"similar",1,2,"similar <k> [percent]"},{"block",1,1,"block <word>"},{"unblock",1,1,"unblock <word>"},
    // Register blocklist reporting and filter experiments.
    {"blocked",0,0,"blocked"},{"fptest",4,4,"fptest <bloom|counting> <m> <k> <n>"},
    // Register checker, fuzzer, script and shutdown commands.
    {"check",1,1,"check on|off"},{"fuzz",2,2,"fuzz <seed> <count>"},{"run",1,1,"run <file>"},{"exit",0,0,"exit"}
};
}
void Engine::dispatch(const Array<Arg>& a){
    // The first token names the command family.
    string cmd=a[0].value;
    // Start with no matching command definition.
    const Command* rule=nullptr;
    // Look up its argument contract before dispatch.
    for(const auto& item:table)if(cmd==item.name){rule=&item;break;}
    // Reject an unrecognized command before changing engine state.
    require(rule!=nullptr,"unknown command \""+cmd+"\"");
    // Exclude the command name when counting supplied arguments.
    int argc=a.size()-1;
    // Build the exact usage error for this command.
    string usage=string("usage: ")+rule->syntax;
    // Reject missing and excess arguments consistently.
    require(argc>=rule->least&&argc<=rule->most,usage);
    // Extract the first two optional arguments without indexing a missing slot.
    string x=argc?a[1].value:"",y=argc>1?a[2].value:"";
    // Print the current directory even when a document is open.
    if(cmd=="pwd")out<<folder->path<<"\n";
    // Use the same explorer creation path with the appropriate node type.
    else if(cmd=="new"||cmd=="mkdir")create(x,cmd=="mkdir");
    // Resolve the file before changing the editor and working folder.
    else if(cmd=="open"){Entry* n=document(x);opened=n;folder=n->parent;}
    // These commands all need an existing explorer node.
    else if(cmd=="cd"||cmd=="props"||cmd=="rm"||cmd=="star"||cmd=="unstar"){
        // Resolve the supplied path once for this command.
        Entry* n=resolve(x);
        // Report missing files or folders using the original spelling.
        require(n!=nullptr,x+" does not exist");
        // Changing folder closes the editor while leaving its staging queue intact.
        if(cmd=="cd"){require(!n->doc,x+" is not a folder");folder=n;opened=nullptr;}
        // Delegate document metadata formatting to the explorer.
        else if(cmd=="props")properties(n);
        // Transfer the selected item into the recycle bin.
        else if(cmd=="rm")remove(n);
        else{
            // Reject stars on directories.
            require(n->doc!=nullptr,"only files can be starred");
            // Compute the desired state from the requested operation.
            bool star=cmd=="star";
            // Refuse redundant state changes with the specified error.
            require(star!=n->doc->starred,n->name+(star?" is already starred":" is not starred"));
            // Apply the validated star change.
            n->doc->starred=star;
        }
    }else if(cmd=="ls"){
        // A direction alone applies to the default name key.
        if(argc==1&&(x=="asc"||x=="desc")){y=x;x="name";}
        // Plain ls defaults to a case-insensitive name sort.
        if(x.empty())x="name";
        // Reject an unsupported key or direction.
        require((x=="name"||x=="size"||x=="ext"||x=="modified")&&(y.empty()||y=="asc"||y=="desc"),usage);
        // Pass the validated direction to the stable explorer sort.
        list(x,y=="desc");
    // Parse the permanent bin number and restore that item.
    }else if(cmd=="restore")restore(number(x));
    // Reclaim permanently deleted entries and their shared references.
    else if(cmd=="emptybin")emptyBin();
    else if(cmd=="bin"){
        // Use the required empty result when there are no detached items.
        if(!bin.size())out<<"the bin is empty\n";
        for(int i=0;i<bin.size();++i){
            // Read the original location from the bin record.
            auto& b=bin[i];
            // Print the item number, file or folder name and original directory.
            out<<b.id<<" "<<b.node->name<<(b.node->doc?"":"/")<<"  from "<<b.from;
            if(!b.node->doc){
                // Count documents rather than counting immediate child nodes.
                int count=0;
                for(int j=0;j<files.size();++j)
                    // An item includes each document with this folder on its parent chain.
                    for(Entry* p=files[j];p;p=p->parent)if(p==b.node){++count;break;}
                // Display descendant document counts for folders only.
                out<<"  ("<<plural(count,"document","documents")<<")";
            }
            out<<"\n";
        }
    }else if(cmd=="as"){
        // Insert and edit include both a line position and replacement text.
        bool positional=y=="edit"||y=="insert";
        // Add also takes quoted text, while delete and embed use other argument forms.
        bool text=positional||y=="add";
        // Reject an unknown author's operation name before dispatch.
        require(text||y=="delete"||y=="embed",usage);
        // Derive the usage string from the specific editing verb.
        string syntax="usage: as <author> "+y+(positional?" <n> \"text\"":y=="add"?" \"text\"":y=="delete"?" <n>":" <name>");
        // Calculate the exact token count for the chosen operation.
        int wanted=positional?4:3;
        // Reject unquoted line contents, including multiword unquoted text.
        if(text&&argc>=wanted&&!a[wanted].quoted)throw string("text must be inside double quotes");
        // Check for omitted arguments or extras after otherwise legal text.
        require(argc==wanted,syntax);
        // Pass a line position only for verbs that use one.
        string pos=positional||y=="delete"?a[3].value:"";
        // Forward the decoded author, operation, position and line contents.
        edit(x,y,pos,y=="delete"?"":a[wanted].value);
    }else if(cmd=="show"){
        // Track the current expansion path independently for this display.
        bool active[50]={};
        // Count flagged top-level lines for the final status.
        int blocked=0;
        // Start display at indentation level zero.
        display(current(),0,active,blocked);
    // Turn the current staging queue into a new saved version.
    }else if(cmd=="save")save();
    // Undo all pending edits in reverse order.
    else if(cmd=="discard")discard();
    // Count authors on current working lines.
    else if(cmd=="authors")authors();
    // Walk the current first-parent chain newest first.
    else if(cmd=="log")log();
    // Reconstruct the selected old version in a temporary tree.
    else if(cmd=="view")view(x);
    // Resolve the source file and create an independently editable branch.
    else if(cmd=="fork")create(y,false,document(x));
    // Resolve both documents before starting the ancestor traversal.
    else if(cmd=="common"){Entry* first=document(x);common(first,document(y));}
    // Resolve a whole-word or prefix search across live documents.
    else if(cmd=="search")search(x);
    // Parse a nonnegative maximum BFS distance.
    else if(cmd=="related")related(small(x));
    else if(cmd=="backlinks"){
        // Read the current document's direct reverse adjacency list.
        auto& incoming=links.in[current()->doc->slot];
        // Print each incoming neighbour once in edge-creation order.
        for(int i=0;i<incoming.size();++i)out<<label(slots[incoming[i].slot])<<"\n";
    }else if(cmd=="broken"||cmd=="orphans"){
        // Scan the document registry in increasing FileID order.
        for(int i=0;i<files.size();++i){
            Entry* n=files[i];
            // Recycled files do not appear in graph query results.
            if(!n->live)continue;
            // A live document with no incoming ordinary links is an orphan.
            if(cmd=="orphans"){if(!links.in[n->doc->slot].size())out<<label(n)<<"\n";continue;}
            // Inspect the saved reference spellings so missing targets can be named.
            auto& refs=n->doc->missing;
            // Print the unresolved list maintained by saves and namespace changes.
            for(int j=0;j<refs.size();++j)
                // Print the unresolved spelling and distinguish ordinary links from embeds.
                out<<label(n)<<" -> "<<refs[j].target<<(refs[j].embed?" (embed)\n":" (link)\n");
        }
    // Use the default threshold of eighty percent when none was supplied.
    }else if(cmd=="similar")similar(small(x),argc==2?small(y):80);
    // Block and unblock share normalization and exact membership validation.
    else if(cmd=="block"||cmd=="unblock")blocklist.change(x,cmd=="block",out);
    // Print the sorted blocklist and avoided lookup count.
    else if(cmd=="blocked")blocklist.print(out);
    else if(cmd=="fptest"){
        // Validate the experiment mode before allocating a filter.
        require(x=="bloom"||x=="counting",usage);
        // Pass position count, hash count and number of inserted synthetic words.
        experiment(x=="counting",small(y),small(a[3].value),small(a[4].value),out);
    }else if(cmd=="check"){
        // Only the two specified checker settings are valid.
        require(x=="on"||x=="off",usage);
        // Beginning a new checking interval resets its completed-command count.
        if(x=="on"){if(!checking)checks=0;checking=true;}
        // Closing an active interval emits its summary.
        else if(checking)summary();
    // Run the named script against this existing engine.
    }else if(cmd=="run")script(x);
    // Give the seeded workload its own clean engine and transcript.
    else if(cmd=="fuzz")fuzz(number(x),small(y));
    // Finish the active checking interval and signal the input loop to stop.
    else if(cmd=="exit")finish();
}
void Engine::summary(){
    // Report how many commands were actually checked in this interval.
    out<<"invariants: all ok (checked after "<<plural(checks,"command","commands")<<")\n";
    // Disable checks after printing the summary.
    checking=false;
}
void Engine::finish(){
    // Close any outstanding checking interval once.
    if(checking)summary();
    // Stop nested scripts and the outer input loop.
    stopping=true;
}
void Engine::execute(const string& input,bool echo){
    // Work with a copy so line-ending normalization preserves the caller's input.
    string line=input;
    if(!line.empty()&&line.back()=='\r')line.pop_back(); // Accept CRLF scripts on any host.
    // Locate the first command character after optional indentation.
    auto start=line.find_first_not_of(" \t\r\n");
    // Skip blank and comment lines before echoing or advancing the clock.
    if(start==string::npos||line[start]=='#')return;
    // Echo script input with the breadcrumb in effect before the command.
    if(echo)out<<prompt()<<line<<"\n";
    ++tick; // Failures advance the clock, comments and blanks do not.
    // Remember whether this command began while checking was enabled.
    bool verify=checking;
    try{
        // Parse quoting and escapes before invoking any command.
        auto args=split(line);
        // Exclude checker-control commands and shutdown from the count.
        if(args[0].value=="check"||args[0].value=="exit")verify=false;
        // Apply the command through its validated dispatch path.
        dispatch(args);
    }catch(const string& error){
        // Structural failures end the run so later commands cannot obscure the cause.
        if(error.compare(0,17,"INVARIANT FAILED:")==0)throw;
        // Ordinary errors are printed and the script proceeds to its next line.
        out<<"error: "<<error<<"\n";
    }
    // Verify the resulting state and count the completed check.
    if(verify&&!stopping){check();++checks;}
}
void Engine::script(const string& filename){
    // Prevent a running script from immediately re-entering the same filename.
    for(int i=0;i<scripts.size();++i)require(scripts[i]!=filename,"recursive script "+filename);
    // Open the file strictly for input.
    std::ifstream input(filename);
    // Report a failed open before pushing a script frame.
    require(input.is_open(),"cannot open script "+filename);
    // Record the active filename while its commands run.
    scripts.push(filename);
    string line;
    // Read until end of file or until any nested command requests exit.
    while(!stopping&&std::getline(input,line))execute(line,true);
    // Remove the file from the active-script stack on a normal return.
    scripts.pop();
    // Distinguish ordinary EOF from a stream I/O failure.
    require(!input.bad(),"cannot read script "+filename);
}
