#include "engine.hpp"
#include <fstream> // Initialize the same standard stream facets used for script input.
// Read the global allocation counter implemented in allocation.cpp.
unsigned long long allocationsMade();
// Read the matching deallocation counter after engine shutdown.
unsigned long long allocationsFreed();
// Choose keyboard or script input from the optional process argument.
int main(int argc,char* argv[]){
    // Start with a successful exit status.
    int status=0;
    // Exclude only runtime storage that already existed when main started.
    // The first formatted read/write may create process-lifetime locale facets.
    // Warm these standard-stream paths before measuring project-owned lifetimes.
    {
        // Construct a standard file buffer without opening or creating any file.
        std::filebuf fileBuffer;
        fileBuffer.pubimbue(fileBuffer.getloc()); // Initialize file character conversion before opening the first script.
        // Construct the same kind of input stream used by scripts.
        std::ifstream reader;
        // Initialize its newline conversion outside the measured engine lifetime.
        reader.widen('\n');
        // Warm the keyboard stream's corresponding cached character conversion.
        std::cin.widen('\n');
        // Create a temporary output sink so formatting warm-up produces no user-visible text.
        class Sink:public std::streambuf{
            // Discard each warm-up character while reporting a successful write.
            int_type overflow(int_type c)override{return traits_type::not_eof(c);}
        } sink;
        // Attach a standard output stream to that sink.
        std::ostream formatted(&sink);
        // Exercise the numeric formatting and newline paths used by transcripts.
        formatted<<0<<ID(0)<<std::endl;
    }
    // Take the baseline after standard-library initialization and before creating any project object.
    ID initialMade=allocationsMade(),initialFreed=allocationsFreed();
    {
        try{
            // Construct one engine directing all user-visible output to the console.
            Engine engine(cout);
            // Reject invocations containing more than one script filename.
            if(argc>2){cout<<"error: usage: papertrail [script.txt]\n";status=1;}
            // With a filename, execute it and then follow the normal exit path.
            else if(argc==2)engine.script(argv[1]);
            else{
                // Reuse one string for successive keyboard command lines.
                string line;
                // Continue until exit was typed or keyboard input ends.
                while(!engine.done()){
                    // Flush the breadcrumb so the user sees it before typing.
                    cout<<engine.prompt()<<std::flush;
                    // End the session cleanly at keyboard EOF.
                    if(!std::getline(std::cin,line))break;
                    // Keyboard input is already visible on a terminal and needs no script echo.
                    engine.execute(line,false);
                }
            }
            if(!engine.done())engine.finish(); // EOF has the same cleanup as exit.
        }catch(const string& message){
            // Keep an invariant diagnostic's required text and prefix.
            if(message.compare(0,17,"INVARIANT FAILED:")==0)cout<<message<<"\n";
            // Other fatal command-line errors use the standard error prefix.
            else cout<<"error: "<<message<<"\n";
            // Return a failure exit status after leaving the diagnostic handler.
            status=1;
        }catch(...){
            // Handle an unexpected exception after automatic cleanup has unwound the engine.
            cout<<"error: unable to complete operation\n";
            status=1;
        }
    } // Destroy every engine-owned object, stream and input string before counting.
    // Subtract the startup baseline to measure the complete project lifetime.
    ID made=allocationsMade()-initialMade,freed=allocationsFreed()-initialFreed;
    // Report any residual allocation and make the process exit unsuccessfully.
    if(made!=freed){cout<<"LEAK: "<<made-freed<<" live allocations\n";return 1;}
    // Show both totals so the user can verify that they match.
    cout<<"allocations: "<<made<<" made, "<<freed<<" freed, 0 live\n";
    // Return the status established by argument validation, execution or cleanup.
    return status;
}
