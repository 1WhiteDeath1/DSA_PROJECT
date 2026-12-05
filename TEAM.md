# Team Split

The code is divided into three parts by rubric section, so each teammate owns whole rubric rows and can explain them in a viva. Files stay where they are, so the build command is unchanged.

| | Member 1: Foundations, Console and Testing | Member 2: Explorer, Text and History | Member 3: Search, Graphs and Filters |
|---|---|---|---|
| Rubric rows | 1–14, 52–54 | 15–31 (and 32–36 if merge is built) | 37–51 |
| Code marks | 46 | 62 | 56 |
| Report rows | 55, 64, 65 (9 marks) | 56, 61, 62 (8 marks) | 57–60, 63 (13 marks) |
| Approx. lines | ~1,450 | ~1,100 | ~950 |

Member 1 has the most lines, but most of them are simple containers and plumbing. Member 2 has the hardest algorithms (AVL tree and commit DAG).

---

## Member 1: Foundations, Console and Testing

**Rubric:** Build and Code Quality (1–4), Foundations (5–10), Console, Input Checks and Output (11–14), Testing Tools (52–54).

| File | What it contains |
|---|---|
| `core.hpp` | Dynamic array, ring queue, stack, chained hash map and set, integer and FNV-1a hashes, stable merge sort, name and token validation |
| `engine.hpp` | The `Engine` class declaration that ties every part together. Member 1 keeps it compiling, and the others add their declarations here. |
| `main.cpp` | Program entry, script mode from argv, shutdown |
| `console.cpp` | `dispatch`, `execute`, `script`, `finish`, `summary`: command table, argument parsing, quoting, usage errors, tick counting, the `run` command. Also the small `backlinks`, `broken`, `orphans` and `blocked` printers (Member 3 should know these too). |
| `allocation.cpp` | Global `operator new` and `operator delete` replacements and the leak report |
| `check.cpp` | `check`: the invariant checker, which rebuilds data from saved text and compares it with every structure |
| `fuzz.cpp` | `fuzz`, `generated`: seeded random command generator and replay file |
| `tests/foundations.cpp`, `tests/scenario.txt` | Unit tests and the end-to-end script |

**Also responsible for:** keeping the whole build warning-free (`/W4 /WX` on MSVC) and running the scenario, unit tests and fuzzer before submission.

---

## Member 2: Explorer, Document Text and History

**Rubric:** The Explorer (15–20), Document Text (21–25), Staging, Commits and History (26–31). Merge (32–36) also falls here if the team implements it, because it builds on commits and LCA.

| File | What it contains |
|---|---|
| `text.hpp` | Positional AVL tree: `Line` node, `refresh`, `rotate`, `balance`, insert after anchor, erase, `select`, `rank`, LineID map, `Op` records and their inverses |
| `model.hpp`, lines 1–153 | `Commit`, `replay`, `Common`, `History`: commit DAG, reference counting and cascading frees, first-parent log, LCA stamping |
| `model.hpp`, lines 220–253 | `Doc`, `Entry`, `BinItem`: document state, N-ary tree nodes, recycle bin items |
| `editor.cpp` | `edit`, `save`, `discard`, `display` (show), `authors`, `log`, `view`, `common` |
| `explorer.cpp` (tree parts) | `current`, `target`, `document`, `create` (new and fork), `destroy`, `label`, `prompt` (breadcrumb), `list` (ls and stars), `properties`, `remove`, `restore`, `emptyBin` |

---

## Member 3: Search, Link Graph, Similarity and Blocklist

**Rubric:** Search (37–41), Link Graph and Embeds (42–45), Similarity Checker (46–48), Blocklist (49–51).

| File | What it contains |
|---|---|
| `index.hpp` | Order-3 B+ tree: posting lists, leaf and internal splits, borrow and merge on delete, linked leaves, prefix range scan |
| `filters.hpp` | Bloom filter, counting Bloom filter and blocklist, bounded min-heap, the `fptest` experiment |
| `queries.cpp` | `search` (Bloom check then B+ tree), `related` (BFS with the ring queue), `similar` (shingles, containment score, top-k) |
| `model.hpp`, lines 154–219 and 254–330 | `Ref`, `markup`, `referenceDelta`: parsing `[[links]]` and `{{embed:...}}`. `Edge`, `Graph`: counted adjacency lists. `indexOp`: updating postings per op. |
| `explorer.cpp` (graph parts) | `attach`, `detach`, `resolve`, `sync`, `syncAll`, `publish`, `checkNewCycles`, `cycleText`: keeping link and embed edges current, iterative DFS cycle check |

---

## Shared boundaries

These are the places where one member's code calls another's. Both owners should understand the hand-off.

- **`save` (Member 2) → index and graphs (Member 3):** `save` in `editor.cpp` calls `indexOp`, updates commit Bloom filters and re-checks embed edges.
- **`fork`, `rm`, `restore`, `emptybin` (Member 2) → Member 3:** these copy, hide or purge postings and re-resolve links.
- **Everything → `core.hpp` (Member 1):** every structure is built on `Array`, `Queue`, `Stack`, `Map` and `stableSort`.
- **`check.cpp` (Member 1):** checks invariants for all three parts, so Members 2 and 3 should tell Member 1 when a structure changes.
