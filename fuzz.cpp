#include "engine.hpp"
#include <fstream> // Section 5.12 requires an immediately replayable text file.
namespace{
Word draw(Word& state,Word limit){
    // Apply the specified linear congruential recurrence modulo two to the power of 31.
    state=(state*1103515245u+12345u)&0x7fffffffu;
    return (state>>8)%limit; // Use higher bits for choices; the underlying state is exact.
}
// Capture the nested engine's output without displaying thousands of ordinary commands.
class QuietBuffer:public std::streambuf{
    // Assemble one line at a time so diagnostics can be recognized reliably.
    string line;
public:
    // Preserve any command error for the fuzzer's validity assertion.
    string error;
protected:
    int_type overflow(int_type value)override{
        // Accept an end-of-file notification without adding a character.
        if(traits_type::eq_int_type(value,traits_type::eof()))return traits_type::not_eof(value);
        // Convert a stream-buffer value into its byte character.
        char c=traits_type::to_char_type(value);
        // Append ordinary output characters to the current line.
        if(c!='\n')line+=c;
        else{
            // Remember errors because this generator promises valid commands.
            if(line.compare(0,7,"error: ")==0)error=line;
            // A new line begins with an empty capture buffer.
            line.clear();
        }
        return value;
    }
};
}
string Engine::generated(Word& state,int step){
    // The step number gives generated file and folder names unique suffixes.
    string suffix=num(step);
    // Bootstrap an empty engine with a document.
    if(!files.size())return "new d"+suffix;
    Array<Entry*> live;
    // Build candidates only from entries that can be reached by commands.
    for(int i=0;i<files.size();++i)if(files[i]->live)live.push(files[i]);
    // Recover an existing bin item when every document is hidden.
    if(!live.size())return "restore "+num(bin[0].id);
    // Pick an existing live document by a deterministic random draw.
    Entry* choice=live[static_cast<int>(draw(state,static_cast<Word>(live.size())))];
    // Choose a command family for this step.
    Word action=draw(state,28);
    // Create an independent history while keeping randomized runs reasonably small.
    if(action==0&&files.size()<20)return "new d"+suffix;
    // Give the generated folder a new name.
    if(action==1)return "mkdir f"+suffix;
    if(action==2){
        // Exercise parent traversal from a nested working directory.
        if(folder!=&root)return "cd ..";
        for(int i=folder->children.size()-1;i>=0;--i)
            // Enter an existing child folder when one is available.
            if(!folder->children[i]->doc)return "cd "+folder->children[i]->name;
        // Use a valid path query when there is no child folder.
        return "pwd";
    }
    // Toggle the star using its current state so the command is valid.
    if(action==3)return string(choice->doc->starred?"unstar ":"star ")+choice->path;
    // Restore a known bin number.
    if(action==4&&bin.size())return "restore "+num(bin[0].id);
    // Exercise permanent reclamation when the bin contains something.
    if(action==5&&bin.size())return "emptybin";
    // Choose a clean file without incoming embeds for this removal scenario.
    if(action==6&&!choice->doc->staged.size()&&!embeds.in[choice->doc->slot].size()
       // Exclude outgoing embeds too so random restoration remains valid.
       &&!embeds.out[choice->doc->slot].size())return "rm "+choice->path;
    if(action==7){
        // Select a token from a small pool to exercise repeat block and unblock operations.
        string key="w"+num(draw(state,16));
        // Consult the exact set to choose the legal direction of the update.
        return (blocklist.has(key)?"unblock ":"block ")+key;
    }
    // Fork only from a clean saved source.
    if(action==8&&files.size()<20&&!choice->doc->staged.size())return "fork "+choice->path+" b"+suffix;
    // Ensure an editor exists and periodically switch to another live document.
    if(!opened||action==9)return "open "+choice->path;
    Doc& d=*opened->doc;
    // Use the active line count when generating legal one-based positions.
    int n=d.text.size();
    // Keep generated saves valid even if another document gained an edge meanwhile.
    if(action==10&&!d.staged.size()&&!choice->doc->staged.size()&&choice!=opened){
        // Track tentative embed additions in documents that have not saved yet.
        bool pendingEmbed=false;
        for(int i=0;i<files.size();++i){
            // Inspect each document's pending operation queue.
            auto& ops=files[i]->doc->staged;
            // Notice any unsaved embed whose later save could change reachability.
            for(int j=0;j<ops.size();++j)if(ops.get(j).newText.find("{{embed:")!=string::npos)pendingEmbed=true;
        }
        // Require the edge to be acyclic now and leave room for its new line.
        if(!pendingEmbed&&!embeds.path(choice->doc->slot,d.slot).size()&&n<5000)
            // Generate an ordinary embed command that can be replayed from the saved script.
            return "as eva embed "+choice->path;
    }
    // Exercise saving, including the no-op case of an empty staging queue.
    if(action<=12)return "save";
    // Occasionally undo every staged operation in reverse order.
    if(action==13)return "discard";
    // Exercise linked-leaf prefix scans against the generated vocabulary.
    if(action==14)return "search w*";
    // Exercise a two-hop breadth-first search.
    if(action==15)return "related 2";
    // Choose a short legal author name from a repeatable pool.
    string actor="as u"+num(draw(state,4))+" ";
    // Create three tokens per line so the similarity vocabulary can cross line boundaries.
    Word first=draw(state,40); // Sequence each generator step explicitly across compilers.
    Word second=draw(state,40);
    Word third=draw(state,40);
    string value="\"w"+num(first)+" w"+num(second)+" w"+num(third);
    // Occasionally append markup that contributes a saved link.
    if(action==16)value+=" [["+choice->path+"]]";
    // Close the quoted text before constructing the command.
    value+="\"";
    // Select an existing line for deletion, including when the document is full.
    if(n&&(action==17||action==18||n>=5000))return actor+"delete "+num(1+draw(state,n));
    // Select an existing line and replace its contents.
    if(n&&action<=21)return actor+"edit "+num(1+draw(state,n))+" "+value;
    // Insert at any legal position, including just after the last line.
    if(action<=24)return actor+"insert "+num(1+draw(state,n+1))+" "+value;
    // Otherwise append another line to the working document.
    return actor+"add "+value;
}
void Engine::fuzz(ID seed,int commands){
    // Use the numeric seed as the required replay filename.
    string filename="fuzz_"+num(seed)+".txt";
    // Open the trace for writing before running the generator.
    std::ofstream logFile(filename);
    // Refuse to start if a reproducible trace cannot be recorded.
    require(logFile.is_open(),"cannot write "+filename);
    // Capture the isolated engine's normal output and inspect only failures.
    QuietBuffer buffer;
    // Direct that engine's responses into the capture buffer.
    std::ostream quiet(&buffer);
    Engine fresh(quiet); // Fresh IDs, clock, directory, graphs and documents for each seed.
    // Turn on all invariants before generating its first line.
    fresh.checking=true;
    fresh.tick=1; // Replaying with run in a fresh session first consumes the run command's tick.
    // Reduce the supplied seed to the generator's 31-bit state.
    Word state=static_cast<Word>(seed)&0x7fffffffu;
    // Generate precisely the number of commands the user requested.
    for(int i=0;i<commands;++i){
        // Base the next command on the isolated engine's actual current state.
        string line=fresh.generated(state,i);
        logFile<<line<<std::endl; // Flush before executing so the last failing command survives.
        // Detect a failed trace write before executing the unrecorded command.
        require(static_cast<bool>(logFile),"cannot write "+filename);
        // Execute through the same parser and dispatcher used by the interactive console.
        fresh.execute(line,false);
        // Stop if even a syntactically valid generated command was refused.
        invariant(buffer.error.empty(),"fuzz-command",line+" "+buffer.error);
    }
    // Finish the trace before reporting success.
    logFile.close();
    // Check for deferred write or close errors.
    require(static_cast<bool>(logFile),"cannot finish "+filename);
    // Name the file that can replay the run from an empty engine.
    out<<"fuzz "<<seed<<": "<<commands<<" commands run, written to "<<filename<<"\n";
    // Use the checker’s actual completed count for the summary.
    out<<"invariants: all ok (checked after "<<plural(fresh.checks,"command","commands")<<")\n";
}
