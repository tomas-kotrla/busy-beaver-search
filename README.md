# Busy Beaver search

An exhaustive search for **Busy Beaver** Turing machines. For a given number of states N (2 symbols), it finds the machine that starts on a blank tape, eventually halts, and leaves the most 1s on the tape. It uses classical state-space search (DFS) with symmetry pruning and simple non-halting detection, and no machine learning. The number of states is a command-line flag. The program reproduces the known values Σ(1) = 1, Σ(2) = 4, Σ(3) = 6 and Σ(4) = 13. The 3-state search takes a few seconds, and 4 states takes considerably longer.

The Busy Beaver function is not computable, because computing it would solve the halting problem. The search therefore combines three things: pruning to keep the space small, cheap detectors that catch obvious non-halters, and a step budget for the rest.

*Semestral project for ZUM (Fundamentals of Artificial Intelligence), CTU FIT. Graded A.*

![Execution trace of the winning 3-state machine: state per step, tape, head highlighted](docs/trace.png)

<img src="docs/output.png" alt="Search summary: best machine found and search statistics" width="420">

## How it works

- **Machines are built lazily during the search.** A search node is a partially defined Turing machine (the rules found so far) together with its current state, tape and head position. The machine runs on its existing rules until it reaches a (state, symbol) pair that has no rule yet. At that point the DFS branches, with one child for every possible new rule. No visited set is needed, because rules are only ever added.
- **Pruning of symmetric and redundant machines:**
  - *All states before HALT:* a HALT transition is offered only after every state has been used. Otherwise the search would include machines that really have fewer states.
  - *No mirroring:* the first rule always moves right, because a machine that starts by moving left is a mirror image.
  - *No renaming:* a transition can lead only to states already used or to the next unused one. This removes machines that are identical except for the names of their states.
- **Non-halting detection:**
  - *Infinite drift:* the machine keeps the same state while moving into blank tape, so it will never stop.
  - *Loop detection:* the program records each (state, head, visited tape) snapshot and stops when one repeats.
  - *Step budget:* anything that runs for 1,000 steps is treated as non-halting.
- **Sparse tape:** the tape is an `std::unordered_set<int>` of the positions that hold a 1, so it is unbounded in both directions.

## Effect of the pruning (3 states, 1,000-step budget)

| Pruning enabled | Halting machines | Non-halting machines |
|---|---:|---:|
| None (brute force) | 28,340 | 77,936 |
| All states before HALT | 28,048 | 77,936 |
| + no mirroring | 14,024 | 38,968 |
| + no renaming | **7,012** | **19,485** |

The pruning cuts the number of machines the search has to evaluate to about a quarter, and every configuration still finds the same optimum of 6 ones.

## Tech stack

C++17, standard library only. The visualization uses ANSI escape codes in the terminal.

## Build and run

```bash
g++ -O2 -std=c++17 bb.cpp -o bb
./bb                               # interactive: step through the search
./bb --disable-print-interactive   # run the full search and print the summary and winner's trace
```

Options:

| Flag | Effect |
|---|---|
| `--states=N` | Number of states to search (default 3). |
| `--disable-n-states` | Allow HALT before all states are used. |
| `--disable-mirror` | Allow the first rule to move left. |
| `--disable-rename` | Allow branching into any unused state. |
| `--disable-loop-detect` | Turn off loop detection. This is faster but catches fewer non-halters. |
| `--disable-print-interactive` | Skip the step-by-step search printout. |

In interactive mode, press **Enter** to expand the next search node, **S** to skip to the end, and **P** to print the execution trace of the current machine (halting machines only).

## License

MIT
