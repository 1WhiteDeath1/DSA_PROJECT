# PaperTrail

PaperTrail is an in-memory C++ document explorer. This reference implementation covers the assignment through branching, search, links, embeds, similarity, the blocklist and the testing tools. Rubric items 32–36 are excluded. Entering `merge` produces the standard unknown-command response.

The assignment requires submitted code to be written and understood by the student team. Use this package to study the implementation and verify your team's work.

## Build and run on Windows

Open **PaperTrail.vcxproj** in Microsoft Visual Studio and press **Ctrl + F5**. The project lists only the application sources.

To compile from the command line, open **Developer PowerShell for Visual Studio** in the extracted folder that contains `main.cpp`. Compile all eight top-level source files together.

```powershell
cl /nologo /std:c++14 /EHsc /W4 /WX /O2 /utf-8 *.cpp /Fe:papertrail.exe
.\papertrail.exe
```

If you use an IDE, add the eight top-level `.cpp` files and the top-level headers to one console project. The test program under `tests` has a separate `main`.

For a GCC toolchain, the equivalent build command is shown below. The verified builds used Microsoft Visual C++.

```sh
g++ -std=c++14 -O2 -Wall -Wextra -pedantic allocation.cpp check.cpp console.cpp editor.cpp explorer.cpp fuzz.cpp main.cpp queries.cpp -o papertrail
```

## Try the editor

Type the following at PaperTrail's prompt. The first search has no matches because the edit is staged. After `save`, the next search finds the line.

```text
new notes.txt
open notes.txt
as alice add "Buy milk."
show
search milk
save
search milk
fork notes.txt copy.txt
common notes.txt copy.txt
exit
```

## Run the supplied checks

```powershell
.\papertrail.exe tests/scenario.txt
cl /nologo /std:c++14 /EHsc /W4 /WX /O2 /utf-8 tests/foundations.cpp allocation.cpp /Fe:foundations.exe
.\foundations.exe
```

The scenario deliberately requests a historical commit on the wrong branch, attempts two cyclic embeds and enters the excluded `merge` command. These four errors are expected. The remaining commands continue, the invariant checker reports its completed count, and the allocation report ends with `0 live`.

For a seeded run, enter `fuzz 42 5000` in PaperTrail. It starts an isolated empty engine, checks every generated command and writes `fuzz_42.txt` to the working directory. To replay, start a fresh PaperTrail session and enter `run fuzz_42.txt`. Running a script as the process argument exits after its last line. Running it with `run` returns to the prompt.

## Source map

| File | What to study |
| --- | --- |
| `main.cpp`, `console.cpp` | Input modes, quoting, command validation, prompts, tick counting and shutdown |
| `core.hpp` | Growing arrays, ring queues, stacks, chained hash table, stable merge sort, text parsing and hashes |
| `text.hpp`, `editor.cpp` | Positional AVL insert/delete, rank/select, permanent line IDs, reversible edits, staging and commit commands |
| `model.hpp`, `engine.hpp` | Commit ownership and ancestry, document state, links, counted edges and iterative DFS |
| `explorer.cpp` | Navigation, properties, sorting, stars, bin, restore and link healing |
| `index.hpp`, `queries.cpp` | Order-three B+ tree, exact/prefix search, BFS and similarity ranking |
| `filters.hpp` | Packed Bloom bits, sticky counting Bloom counters, blocklist, bounded min-heap and false-positive experiment |
| `check.cpp`, `fuzz.cpp` | Independent reconstruction of saved data, invariant checks, seeded generation and replay logging |
| `allocation.cpp` | Global allocation/deallocation replacements, including array, sized, nonthrowing and C++17 over-aligned forms |

## Header justification

| Standard header | Where and why |
| --- | --- |
| `<iostream>` | The PDF permits standard console streams. The same stream interface routes the isolated fuzzer's output to an in-memory diagnostic buffer. |
| `<string>` | The PDF permits `std::string`. It owns names, input lines and tokens. Its decimal conversion formats IDs. |
| `<fstream>` | A filename received through argv or `run` requires a standard file stream. Section 5.12 also requires writing the generated replay script. Startup initializes file-stream conversion before measuring engine lifetimes. |
| `<cstdlib>` | The required global allocation replacements need an underlying raw storage allocator. Calling ordinary `new` inside its own replacement would recurse. Here `malloc` and `free` serve only that allocator. |
| `<new>` | The replacement allocation interface uses the standard `bad_alloc`, allocation failure handler, placement form, nonthrowing tag and, under C++17, explicit alignment type. |
| `<cstddef>` | The tracker needs the portable fundamental alignment guarantee supplied by `std::max_align_t`. Relying on an incidental declaration from another header is not portable. |

The last three headers appear only in the allocation tracker. Containers, sorting, hashing, graph traversal, random generation, Bloom arithmetic and the false-positive formula are implemented in the source. Domain errors use the permitted string type and built-in C++ exceptions.

## Implementation choices

- The B+ tree uses order three for both regular and fuzz runs. Small nodes make splits, borrowing, merging and root collapse easier to trace.
- A commit filter defaults to 32,768 bits and three hash positions. The constructor in `filters.hpp` holds these defaults. The shingle and blocklist filters explicitly supply their own parameters.
- Names `.` and `..` are reserved for path navigation. Restore repeats the prescribed `_restored` suffix until the path is unique.
- The directory listing and similarity table use spaces between fields. Error wording, IDs, ticks, ordering and status fields follow the transcripts. Allocation totals depend on the toolchain.
- Line limits count UTF-8 characters. File sizes count stored bytes plus one newline per line. Tokenization uses the PDF's ASCII letter/digit rules.
- The blocked-line total in `show` is evaluated from the current text. The cumulative avoided-lookup statistic records edit-time warning checks, consistent with the worked four-avoided-lookups example.
- A fork or restore that heals an unresolved embed into a cycle is refused atomically. The PDF requires an acyclic live embed graph and leaves the wording for this namespace case unspecified.
- In ordinary saves, the candidate graph is checked after all staged edits have been applied. This lets a user delete an offending staged embed and retry the save while preserving the staging queue after a rejection.

