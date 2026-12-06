#include "engine.hpp"
#include <fstream>
unsigned long long allocationsMade();
unsigned long long allocationsFreed();

static void prepareStreams() {
    filebuf fileBuffer;
    fileBuffer.pubimbue(fileBuffer.getloc());
    ifstream reader;
    reader.widen('\n');
    cin.widen('\n');

    class Sink : public streambuf {
        int_type overflow(int_type c) override {
            return traits_type::not_eof(c);
        }
    } sink;

    ostream formatted(&sink);
    formatted << 0 << ID(0) << endl;
}

static int runSession(int argc, char *argv[]) {
    try {
        Engine engine(cout);
        if (argc > 2) {
            cout << "error: usage: papertrail [script.txt]\n";
            engine.finish();
            return 1;
        } else if (argc == 2) {
            engine.script(argv[1]);
        } else {
            string line;
            while (!engine.done()) {
                cout << engine.prompt() << flush;
                if (!getline(cin, line)) {
                    break;
                }
                engine.execute(line, false);
            }
        }
        if (!engine.done()) {
            engine.finish();
        }
        return 0;
    } catch (const string &message) {
        if (message.compare(0, 17, "INVARIANT FAILED:") == 0) {
            cout << message << "\n";
        } else {
            cout << "error: " << message << "\n";
        }
        return 1;
    } catch (...) {
        cout << "error: unable to complete operation\n";
        return 1;
    }
}

int main(int argc, char *argv[]) {
    prepareStreams();
    ID initialMade = allocationsMade();
    ID initialFreed = allocationsFreed();
    int status = runSession(argc, argv);
    ID made = allocationsMade() - initialMade, freed = allocationsFreed() - initialFreed;
    if (made != freed) {
        cout << "LEAK: " << made - freed << " live allocations\n";
        return 1;
    }
    cout << "allocations: " << made << " made, " << freed << " freed, 0 live\n";
    return status;
}
