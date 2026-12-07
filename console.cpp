#include "engine.hpp"
#include <fstream>

namespace {
bool space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

Array<Arg> split(const string &line) {
    Array<Arg> args;
    for (string::size_type i = 0; i < line.size();) {
        if (space(line[i])) {
            ++i;
            continue;
        }
        Arg arg;
        if (line[i] == '"') {
            arg.quoted = true;
            ++i;
            while (i < line.size() && line[i] != '"') {
                if (line[i] == '\\' && i + 1 < line.size() && line[i + 1] == '"') {
                    ++i;
                }
                arg.value += line[i++];
            }
            require(i < line.size(), "text must be inside double quotes");
            ++i;
            require(i == line.size() || space(line[i]), "text must be inside double quotes");
        } else {
            while (i < line.size() && !space(line[i])) {
                arg.value += line[i++];
            }
        }
        args.push(arg);
    }
    return args;
}

struct Command {
    const char *name;
    int least, most;
    const char *syntax;
};

const Command table[] = {{"pwd", 0, 0, "pwd"},
                         {"cd", 1, 1, "cd <path>"},
                         {"ls", 0, 2, "ls [name|modified|size|ext] [asc|desc]"},
                         {"mkdir", 1, 1, "mkdir <name>"},
                         {"new", 1, 1, "new <name>"},
                         {"open", 1, 1, "open <name>"},
                         {"star", 1, 1, "star <name>"},
                         {"unstar", 1, 1, "unstar <name>"},
                         {"props", 1, 1, "props <name>"},
                         {"rm", 1, 1, "rm <name>"},
                         {"bin", 0, 0, "bin"},
                         {"restore", 1, 1, "restore <n>"},
                         {"emptybin", 0, 0, "emptybin"},
                         {"as", 2, 5, "as <author> <operation>"},
                         {"show", 0, 0, "show"},
                         {"authors", 0, 0, "authors"},
                         {"save", 0, 0, "save"},
                         {"discard", 0, 0, "discard"},
                         {"log", 0, 0, "log"},
                         {"view", 1, 1, "view <commit>"},
                         {"fork", 2, 2, "fork <doc> <new-name>"},
                         {"common", 2, 2, "common <doc1> <doc2>"},
                         {"search", 1, 1, "search <word> or search <prefix>*"},
                         {"backlinks", 0, 0, "backlinks"},
                         {"related", 1, 1, "related <h>"},
                         {"broken", 0, 0, "broken"},
                         {"orphans", 0, 0, "orphans"},
                         {"similar", 1, 2, "similar <k> [percent]"},
                         {"block", 1, 1, "block <word>"},
                         {"unblock", 1, 1, "unblock <word>"},
                         {"blocked", 0, 0, "blocked"},
                         {"fptest", 4, 4, "fptest <bloom|counting> <m> <k> <n>"},
                         {"check", 1, 1, "check on|off"},
                         {"fuzz", 2, 2, "fuzz <seed> <count>"},
                         {"run", 1, 1, "run <file>"},
                         {"exit", 0, 0, "exit"}};
}

void Engine::handleEdit(const Array<Arg> &args) {
    const string &author = args[1].value;
    const string &action = args[2].value;
    bool positional = action == "edit" || action == "insert";
    bool needsText = positional || action == "add";
    require(needsText || action == "delete" || action == "embed", "usage: as <author> <operation>");
    int last = positional ? 4 : 3;
    string syntax = "usage: as <author> " + action;
    if (positional) {
        syntax += " <n> \"text\"";
    } else if (action == "add") {
        syntax += " \"text\"";
    } else if (action == "delete") {
        syntax += " <n>";
    } else {
        syntax += " <name>";
    }
    if (needsText && args.size() > last && !args[last].quoted) {
        throw string("text must be inside double quotes");
    }
    require(args.size() == last + 1, syntax);
    string position, value;
    if (positional || action == "delete") {
        position = args[3].value;
    }
    if (action != "delete") {
        value = args[last].value;
    }
    edit(author, action, position, value);
}

void Engine::dispatch(const Array<Arg> &args) {
    string command = args[0].value;
    const Command *rule = nullptr;
    for (const Command &item : table) {
        if (command == item.name) {
            rule = &item;
            break;
        }
    }
    require(rule != nullptr, "unknown command \"" + command + "\"");
    int argumentCount = args.size() - 1;
    string usage = string("usage: ") + rule->syntax;
    require(argumentCount >= rule->least && argumentCount <= rule->most, usage);
    string firstArg = argumentCount ? args[1].value : "", secondArg = argumentCount > 1 ? args[2].value : "";
    if (command == "pwd") {
        out << folder->path << "\n";
    } else if (command == "new" || command == "mkdir") {
        create(firstArg, command == "mkdir");
    } else if (command == "open") {
        Entry *entry = document(firstArg);
        opened = entry;
        folder = entry->parent;
    } else if (command == "cd" || command == "props" || command == "rm" || command == "star" || command == "unstar") {
        Entry *entry = resolve(firstArg);
        require(entry != nullptr, firstArg + " does not exist");
        if (command == "cd") {
            require(!entry->doc, firstArg + " is not a folder");
            folder = entry;
            opened = nullptr;
        } else if (command == "props") {
            properties(entry);
        } else if (command == "rm") {
            remove(entry);
        } else {
            require(entry->doc != nullptr, "only files can be starred");
            bool star = command == "star";
            require(star != entry->doc->starred,
                    entry->name + (star ? " is already starred" : " is not starred"));
            entry->doc->starred = star;
        }
    } else if (command == "ls") {
        if (argumentCount == 1 && (firstArg == "asc" || firstArg == "desc")) {
            secondArg = firstArg;
            firstArg = "name";
        }
        if (firstArg.empty()) {
            firstArg = "name";
        }
        require((firstArg == "name" || firstArg == "size" || firstArg == "ext" || firstArg == "modified") &&
                    (secondArg.empty() || secondArg == "asc" || secondArg == "desc"),
                usage);
        list(firstArg, secondArg == "desc");
    } else if (command == "restore") {
        restore(number(firstArg));
    } else if (command == "emptybin") {
        emptyBin();
    } else if (command == "bin") {
        if (!bin.size()) {
            out << "the bin is empty\n";
        }
        for (int i = 0; i < bin.size(); ++i) {
            BinItem &b = bin[i];
            out << b.id << " " << b.node->name << (b.node->doc ? "" : "/") << "  from " << b.from;
            if (!b.node->doc) {
                int count = 0;
                for (int j = 0; j < files.size(); ++j) {
                    for (Entry *p = files[j]; p; p = p->parent) {
                        if (p == b.node) {
                            ++count;
                            break;
                        }
                    }
                }
                out << "  (" << plural(count, "document", "documents") << ")";
            }
            out << "\n";
        }
    } else if (command == "as") {
        handleEdit(args);
    } else if (command == "show") {
        bool active[50] = {};
        int blocked = 0;
        display(current(), 0, active, blocked);
    } else if (command == "save") {
        save();
    } else if (command == "discard") {
        discard();
    } else if (command == "authors") {
        authors();
    } else if (command == "log") {
        log();
    } else if (command == "view") {
        view(firstArg);
    } else if (command == "fork") {
        create(secondArg, false, document(firstArg));
    } else if (command == "common") {
        Entry *first = document(firstArg);
        common(first, document(secondArg));
    } else if (command == "search") {
        search(firstArg);
    } else if (command == "related") {
        related(small(firstArg));
    } else if (command == "backlinks") {
        Edges &incoming = links.in[current()->doc->slot];
        for (int i = 0; i < incoming.size(); ++i) {
            out << label(slots[incoming[i].slot]) << "\n";
        }
    } else if (command == "broken" || command == "orphans") {
        for (int i = 0; i < files.size(); ++i) {
            Entry *entry = files[i];
            if (!entry->live) {
                continue;
            }
            if (command == "orphans") {
                if (!links.in[entry->doc->slot].size()) {
                    out << label(entry) << "\n";
                }
                continue;
            }
            Refs &refs = entry->doc->missing;
            for (int j = 0; j < refs.size(); ++j) {
                out << label(entry) << " -> " << refs[j].target
                    << (refs[j].embed ? " (embed)\n" : " (link)\n");
            }
        }
    } else if (command == "similar") {
        similar(small(firstArg), argumentCount == 2 ? small(secondArg) : 80);
    } else if (command == "block" || command == "unblock") {
        blocklist.change(firstArg, command == "block", out);
    } else if (command == "blocked") {
        blocklist.print(out);
    } else if (command == "fptest") {
        require(firstArg == "bloom" || firstArg == "counting", usage);
        experiment(firstArg == "counting", small(secondArg), small(args[3].value), small(args[4].value), out);
    } else if (command == "check") {
        require(firstArg == "on" || firstArg == "off", usage);
        if (firstArg == "on") {
            if (!checking) {
                checks = 0;
            }
            checking = true;
        } else if (checking) {
            summary();
        }
    } else if (command == "run") {
        script(firstArg);
    } else if (command == "fuzz") {
        fuzz(number(firstArg), small(secondArg));
    } else if (command == "exit") {
        finish();
    }
}

void Engine::summary() {
    out << "invariants: all ok (checked after " << plural(checks, "command", "commands") << ")\n";
    checking = false;
}

void Engine::finish() {
    if (checking) {
        summary();
    }
    stopping = true;
}

void Engine::execute(const string &input, bool echo) {
    string line = input;
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    string::size_type start = line.find_first_not_of(" \t\r\n");
    if (start == string::npos || line[start] == '#') {
        return;
    }
    if (echo) {
        out << prompt() << line << "\n";
    }
    ++tick;
    bool verify = checking;
    try {
        Array<Arg> args = split(line);
        if (args[0].value == "check" || args[0].value == "exit") {
            verify = false;
        }
        dispatch(args);
    } catch (const string &error) {
        if (error.compare(0, 17, "INVARIANT FAILED:") == 0) {
            throw;
        }
        out << "error: " << error << "\n";
    }
    if (verify && !stopping) {
        check();
        ++checks;
    }
}

void Engine::script(const string &filename) {
    for (int i = 0; i < scripts.size(); ++i) {
        require(scripts[i] != filename, "recursive script " + filename);
    }
    ifstream input(filename);
    require(input.is_open(), "cannot open script " + filename);
    scripts.push(filename);
    string line;
    while (!stopping && getline(input, line)) {
        execute(line, true);
    }
    scripts.pop();
    require(!input.bad(), "cannot read script " + filename);
}
