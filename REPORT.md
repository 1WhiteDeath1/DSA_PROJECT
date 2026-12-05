# PaperTrail implementation notes and verification

## Complexity

Let **N** be the number of lines in one document, **T** the number of distinct indexed tokens, **m** the B+ order, **P** the number of live documents, **S** the maximum distinct shingle count per document, and **C** the number of reachable commits. Hash-table bounds assume the specified hash distributes the keys across the resized buckets.

| Operation | Cost | Reason |
| --- | --- | --- |
| Absolute path lookup | Expected O(1) table probes, O(path bytes) to hash a string | The path table maps the canonical absolute path directly to its entry. Navigation containing `..` resolves its components separately. |
| Line select / rank | O(log N) | Select descends using left-subtree sizes. Rank walks parent links, adding preceding subtree sizes. Both traverse at most the AVL height. |
| Line insert / erase | O(log N) expected including ID map | Descent, successor detachment, metadata repair and rotations follow one AVL path. The node-address map takes expected constant time per insertion or removal, amortized across growth. |
| B+ lookup | O(logₘ T + R) for fixed m and R postings | The index descends once and visits the matching list or linked leaf range. Node comparisons are bounded by the fixed order. Prefix postings are combined in sixteen stable byte passes over two 64-bit IDs, then deduplicated in one pass. |
| End-to-end exact search | O(Pk + logₘ T + R + H log N) for bounded token lengths | Head filters examine P documents with k hash positions. Each surviving printed hit H needs a current rank. If all filters reject, the tree lookup is skipped. |
| Bloom membership | O(k) after hashing the input bytes | Two base hashes are computed once. Each additional position uses arithmetic and one bit or counter check. Hashing a string of length L adds O(L). |
| Backlinks | O(in-degree), plus output bytes | The target's stored incoming list directly contains each distinct source. |
| Related documents / proposed embed cycle | O(V + E) | The ring queue performs BFS. The explicit DFS stack remembers the next neighbour of each vertex. A visited marker prevents revisiting vertices indefinitely. |
| Common ancestor and ahead counts | O(C) time and temporary space | Each head stamps its reachable ancestors, then only those two reachable lists are scanned. Greatest depth and then lowest CommitID determine the winner. |
| Historical view | O(D + U log(Nmax + 1) + output) | Push D first-parent commits and replay their U total operations oldest first. AVL work uses the largest intermediate line count. If each commit has at most A operations, U ≤ D × A. |
| Similarity | O(input token bytes + P²S + P² log(k+1)) expected, plus output | Construct the distinct shingle sets once. Each pair probes both directions and enters a bounded heap. The small document-slot table stores shared fork points, so the final LCA notes take O(1) per retained pair. |
| Stable explorer sorting | O(d log d) comparisons for d entries, plus key calculation and output | Bottom-up merge sort takes from the left input on a tie. Size keys are computed from working lines before sorting. |
| Reference-count cleanup | O(number of released commits and their owned data) | Each lost head or parent reference is decremented once. Reaching zero releases that commit and schedules its parents. |

The invariant checker deliberately performs more work than normal commands. It reconstructs saved versions from commit operations, rebuilds the expected graphs and postings, checks all tree metadata, and replays staging separately against the working tree.

## False-positive experiment

Each run inserted `w0` through `w63`, then queried `x0` through `x9999`. The following are observed program results with the specified FNV-1a and djb2-based double hashing.

| Bits m | Hash positions k | Inserted words n | Formula | False positives / 10,000 | Measured |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 320 | 7 | 64 | 13.78% | 1,754 | 17.54% |
| 640 | 7 | 64 | 0.82% | 83 | 0.83% |
| 1,280 | 7 | 64 | 0.02% | 4 | 0.04% |

With the same 64 words and seven probes, increasing m spreads insertions over more positions. A never-inserted query is then less likely to find all seven positions occupied. The formula `(1 − exp(−kn/m))^k` approximates independent placements. The implementation uses deterministic double hashing and patterned test strings, so the measured proportion can differ. The 1,280-bit run has only four positives, where one query changes the displayed rate by 0.01 percentage points.

## Verification

- Compiled the command-line program in C++14 and C++17 modes with Microsoft Visual C++, warning level 4 and warnings treated as errors.
- The standalone foundation tests passed 1,253 assertions. They cover growth and copying, wrapped ring expansion, hash-chain resizing, stable descending ties, bounded-heap retention, AVL ranks compared with an independent ordered array, repeated B+ splits and deletions, and sticky filter saturation.
- Ran keyboard input, startup scripts, nested `run`, error recovery, stage/save/discard, fork ancestry, historical viewing, exact and prefix searches, counted graph edges, cycles, bin fallback, restoration collisions, working-text similarity, and 50-document and 5,000-line boundaries.
- Exercised seeds 0, 1, 73 and 2026 for 650 generated commands each, and seed 42 for 5,000. Replayed every trace. For seed 42, repeated generation produced identical command text and repeated script execution produced identical output.
- All 32 command-line verification runs passed. Additional cases checked alias counts, a fork and a restore that would heal an embed cycle, fork ancestry after slot reuse, signed line-position errors, and the distinction between UTF-8 character limits and byte sizes.
- The command-line verification runs finished with matching allocation and free counts. The checker validates saved postings against saved lines, even when those lines have staged edits or deletions in the editor.

