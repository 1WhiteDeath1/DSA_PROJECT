#include "engine.hpp"
#include <fstream>

namespace {
Word draw(Word &state, Word limit) {
    state = (state * 1103515245u + 12345u) & 0x7fffffffu;
    return (state >> 8) % limit;
}

class QuietBuffer : public streambuf {
    string line;

public:
    string error;

protected:
    int_type overflow(int_type value) override {
        if (traits_type::eq_int_type(value, traits_type::eof())) {
            return traits_type::not_eof(value);
        }
        char c = traits_type::to_char_type(value);
        if (c != '\n') {
            line += c;
        } else {
            if (line.compare(0, 7, "error: ") == 0) {
                error = line;
            }
            line.clear();
        }
        return value;
    }
};
}

string Engine::generated(Word &state, int step) {
    string suffix = num(step);
    if (!files.size()) {
        return "new d" + suffix;
    }
    Array<Entry *> live;
    for (int i = 0; i < files.size(); ++i) {
        if (files[i]->live) {
            live.push(files[i]);
        }
    }
    if (!live.size()) {
        return "restore " + num(bin[0].id);
    }
    Entry *choice = live[static_cast<int>(draw(state, static_cast<Word>(live.size())))];
    Word action = draw(state, 28);
    if (action == 0 && files.size() < 20) {
        return "new d" + suffix;
    }
    if (action == 1) {
        return "mkdir f" + suffix;
    }
    if (action == 2) {
        if (folder != &root) {
            return "cd ..";
        }
        for (int i = folder->children.size() - 1; i >= 0; --i) {
            if (!folder->children[i]->doc) {
                return "cd " + folder->children[i]->name;
            }
        }
        return "pwd";
    }
    if (action == 3) {
        return string(choice->doc->starred ? "unstar " : "star ") + choice->path;
    }
    if (action == 4 && bin.size()) {
        return "restore " + num(bin[0].id);
    }
    if (action == 5 && bin.size()) {
        return "emptybin";
    }
    if (action == 6 && !choice->doc->staged.size() && !embeds.in[choice->doc->slot].size() &&
        !embeds.out[choice->doc->slot].size()) {
        return "rm " + choice->path;
    }
    if (action == 7) {
        string key = "w" + num(draw(state, 16));
        return (blocklist.has(key) ? "unblock " : "block ") + key;
    }
    if (action == 8 && files.size() < 20 && !choice->doc->staged.size()) {
        return "fork " + choice->path + " b" + suffix;
    }
    if (!opened || action == 9) {
        return "open " + choice->path;
    }
    Doc &d = *opened->doc;
    int n = d.text.size();
    if (action == 10 && !d.staged.size() && !choice->doc->staged.size() && choice != opened) {
        bool pendingEmbed = false;
        for (int i = 0; i < files.size(); ++i) {
            Ring<Op> &ops = files[i]->doc->staged;
            for (int j = 0; j < ops.size(); ++j) {
                if (ops.get(j).newText.find("{{embed:") != string::npos) {
                    pendingEmbed = true;
                }
            }
        }
        if (!pendingEmbed && !embeds.path(choice->doc->slot, d.slot).size() && n < 5000) {
            return "as eva embed " + choice->path;
        }
    }
    if (action <= 12) {
        return "save";
    }
    if (action == 13) {
        return "discard";
    }
    if (action == 14) {
        return "search w*";
    }
    if (action == 15) {
        return "related 2";
    }
    string actor = "as u" + num(draw(state, 4)) + " ";
    Word first = draw(state, 40);
    Word second = draw(state, 40);
    Word third = draw(state, 40);
    string value = "\"w" + num(first) + " w" + num(second) + " w" + num(third);
    if (action == 16) {
        value += " [[" + choice->path + "]]";
    }
    value += "\"";
    if (n && (action == 17 || action == 18 || n >= 5000)) {
        return actor + "delete " + num(1 + draw(state, n));
    }
    if (n && action <= 21) {
        return actor + "edit " + num(1 + draw(state, n)) + " " + value;
    }
    if (action <= 24) {
        return actor + "insert " + num(1 + draw(state, n + 1)) + " " + value;
    }
    return actor + "add " + value;
}

void Engine::fuzz(ID seed, int commands) {
    string filename = "fuzz_" + num(seed) + ".txt";
    ofstream logFile(filename);
    require(logFile.is_open(), "cannot write " + filename);
    QuietBuffer buffer;
    ostream quiet(&buffer);
    Engine fresh(quiet);
    fresh.checking = true;
    fresh.tick = 1;
    Word state = static_cast<Word>(seed) & 0x7fffffffu;
    for (int i = 0; i < commands; ++i) {
        string line = fresh.generated(state, i);
        logFile << line << endl;
        require(static_cast<bool>(logFile), "cannot write " + filename);
        fresh.execute(line, false);
        invariant(buffer.error.empty(), "fuzz-command", line + " " + buffer.error);
    }
    logFile.close();
    require(static_cast<bool>(logFile), "cannot finish " + filename);
    out << "fuzz " << seed << ": " << commands << " commands run, written to " << filename << "\n";
    out << "invariants: all ok (checked after " << plural(fresh.checks, "command", "commands")
        << ")\n";
}
