#include <unordered_set>
#include <vector>
#include <stack>
#include <map>
#include <set>
#include <optional>
#include <cstdint>
#include <iostream>
#include <string>
#include <limits>

// Configuration and Flags
int NUM_STATES = 3; 

// flags for pruning heuristics (defaulting to enabled)
bool FLAG_ONLY_N_STATES     = true; 
bool FLAG_NO_MIRROR         = true; 
bool FLAG_NO_RENAME         = true;
bool FLAG_NO_LOOP_DETECT    = true;
bool FLAG_PRINT_INTERACTIVE = true; 

// step budget per execution run, where non-halters cut off
const int MAX_STEPS = 1000; 

struct Rule {
    int    in_state;
    int8_t in_symbol;
    int8_t out_symbol;
    int    out_state;
    int8_t shift; // -1...left; +1...right
};

// Tape is represented a set of positions where 1 is written
// All other positions are assumed to be 0
struct Node {
    int tm_state;
    std::unordered_set<int> tape; 
    int head;
    std::vector<Rule> ruleset;
    
    int min_visited = 0;
    int max_visited = 0;
};

// Globals

Node INITIAL_NODE = {0, {}, 0, {}};

// Best halting machine found: {ruleset, ones_on_tape}
std::pair<std::vector<Rule>, int> busy_beaver = {{}, -1};

// Out-of-curiosity loggers
int64_t nonhalters_count = 0;
int64_t halters_count = 0;
int64_t drift_detections = 0;
int64_t loop_detections = 0;

// Helpers

// Read the symbol under the head
inline int8_t read_tape(const std::unordered_set<int>& tape, int head) {
    return tape.count(head) ? 1 : 0;
}

// Write a symbol to the tape
inline void write_tape(std::unordered_set<int>& tape, int head, int8_t sym) {
    if (sym) tape.insert(head);
    else     tape.erase(head);
}

// Look up a rule for the given (state, symbol) pair
const Rule* find_rule(const std::vector<Rule>& ruleset, int state, int8_t sym) {
    for (const Rule& r : ruleset)
        if (r.in_state == state && r.in_symbol == sym)
            return &r;
    return nullptr;
}

// Collect the set of TM states (non-HALT) that have defined rules in curr branch
// This is used as a heuristic for allowing the HALT state to te entered
// Because otherwise we would be including machines with less than N states
std::set<int> visited_states(const std::vector<Rule>& ruleset) {
    std::set<int> vs;
    for (const Rule& r : ruleset)
        vs.insert(r.in_state);
    return vs;
}

// Non-halter detection

// Infinite drift
bool is_infinite_drift(const Rule& rule, int head, const Node& node) {
    bool at_right_edge = (head >= node.max_visited) && (read_tape(node.tape, head) == 0);
    bool at_left_edge  = (head <= node.min_visited) && (read_tape(node.tape, head) == 0);

    if (at_right_edge && rule.in_state == rule.out_state && rule.shift == 1)  {
        drift_detections++;
        return true;
    }
    if (at_left_edge  && rule.in_state == rule.out_state && rule.shift == -1){
        drift_detections++;
        return true;
    } 
    return false;
}

struct LoopDetector {
    std::vector<std::string> snapshots = {}; // sorted, for binary-search
};

// Simple loop detection
bool is_looping(const Node& node, LoopDetector& ld) {
    // tm_state (4 bytes) + head (4 bytes) + one bit per cell in window
    int window = node.max_visited - node.min_visited + 1;
    int byte_len = (window + 7) / 8;

    std::string key(4 + 4 + byte_len, '\0');
    // Write tm_state and head into the first 8 bytes.
    for (int i = 0; i < 4; ++i) key[i]     = (node.tm_state >> (i * 8)) & 0xFF;
    for (int i = 0; i < 4; ++i) key[4 + i] = (node.head     >> (i * 8)) & 0xFF;
    // osy ptsd
    // Write tape bits.
    for (int pos = node.min_visited; pos <= node.max_visited; ++pos) {
        if (node.tape.count(pos)) {
            int bit = pos - node.min_visited;
            key[8 + bit / 8] |= (char)(1 << (bit % 8));
        }
    }

    // Binary-search
    auto pos = std::lower_bound(ld.snapshots.begin(), ld.snapshots.end(), key);
    if (pos != ld.snapshots.end() && *pos == key) {
        loop_detections++;
        return true; // caught
    }
    ld.snapshots.insert(pos, std::move(key));
    return false;
}

// Branching

std::vector<Node> branch(const Node& node) {
    int8_t cur_sym = read_tape(node.tape, node.head);

    std::vector<int> candidate_states;
    
    std::set<int> seen = visited_states(node.ruleset);
    // Current state is also already "seen"
    // This handles bugs where the algorithm cant branch into a new
    // tm_state right after entering a never-seen-before tm_state
    seen.insert(node.tm_state);
    // Always allow transitioning to any previously reached state
    for (int s : seen)
        candidate_states.push_back(s);

    // No renaming
    if (FLAG_NO_RENAME) {
        // Only allow next unused state number
        if (seen.size() < NUM_STATES) {
            candidate_states.push_back(seen.size());
        }
    } else {
        // Allow transition to any state
        for (int s = 0; s < NUM_STATES; ++s) {
            if (seen.find(s) == seen.end()) {
                candidate_states.push_back(s);
            }
        }
    }


    
    // Only N States before HALT
    if (FLAG_ONLY_N_STATES) {
        if (seen.size() == NUM_STATES) {
            candidate_states.push_back(NUM_STATES);
        }
    } else {
        candidate_states.push_back(NUM_STATES);
    }
    

    // for first rule, only right shift
    bool first_rule = node.ruleset.empty();

    std::vector<Node> children;

    for (int out_state : candidate_states) {
        for (int8_t out_sym = 0; out_sym < 2; ++out_sym) {
            for (int8_t shift : {-1, 1}) {
                // no mirroring
                if (FLAG_NO_MIRROR && first_rule && shift == -1) {
                    continue; 
                }

                Rule new_rule {node.tm_state, cur_sym, out_sym, out_state, shift};

                Node child = node;
                child.ruleset.push_back(new_rule);
                // Execute the rule immediately
                write_tape(child.tape, child.head, out_sym);
                child.tm_state = out_state;
                child.head += shift;
                if (child.head < child.min_visited) child.min_visited = child.head;
                if (child.head > child.max_visited) child.max_visited = child.head;

                children.push_back(std::move(child));
            }
        }
    }
    return children;
}




// Visualization

// ANSI helpers
#define ANSI_RESET   "\033[0m"
#define ANSI_BOLD    "\033[1m"
#define ANSI_DIM     "\033[2m"

// Background colors for all states
static const char* STATE_COLORS[] = {
    "\033[48;5;27m",
    "\033[48;5;28m",
    "\033[48;5;90m",
    "\033[48;5;30m",
};
#define COLOR_HALT   "\033[48;5;124m"  // red HALT
#define COLOR_HEAD   "\033[48;5;220m\033[38;5;0m" 
#define COLOR_ONE    "\033[38;5;255m"  // 1s are bright
#define COLOR_ZERO   "\033[38;5;240m"  // 0s are little darker

// Show only fixed-size fixed-offset tape window
static const int TAPE_HALF = 24;

void print_trace(const std::vector<Rule>& ruleset) {
    std::cout << "\n";
    std::cout << ANSI_BOLD << "TM execution process:" << ANSI_RESET << "\n" << std::endl;

    std::unordered_set<int> tape;
    int head = 0;
    int state = 0;
    int step = 0;

    while (true) {
        // one row per step

        // State label with color
        const char* state_color = (state == NUM_STATES) ? COLOR_HALT : 
                         (state < 4) ? STATE_COLORS[state] : STATE_COLORS[0];
        // Display state labels are letters
        char state_label = (state == NUM_STATES) ? 'H' : (char)('A' + state);

        // step number (right-aligned in 3 chars)
        std::cout << ANSI_DIM;
        if (step < 10)  std::cout << "  " << step;
        else if (step < 100) std::cout << " " << step;
        else std::cout << step;
        std::cout << ANSI_RESET;
        std::cout << " ";
        std::cout << state_color << ANSI_BOLD << " " << state_label << " " << ANSI_RESET;
        std::cout << "   ";

        // Tape
        for (int c = -TAPE_HALF; c <= TAPE_HALF; ++c) {
            int8_t sym = tape.count(c) ? 1 : 0;
            if (c == head) {
                // Head cell: yellow background
                std::cout << COLOR_HEAD << ANSI_BOLD
                          << (sym ? "1" : "0")
                          << ANSI_RESET;
            } else if (sym) {
                std::cout << COLOR_ONE << "1" << ANSI_RESET;
            } else {
                std::cout << COLOR_ZERO << "0" << ANSI_RESET;
            }
        }
        std::cout << "\n";

        // Stop after printing the HALT row
        if (state == NUM_STATES) break;

        // Apply rule
        int8_t sym = read_tape(tape, head);
        const Rule* rule = find_rule(ruleset, state, sym);
        write_tape(tape, head, rule->out_symbol);
        state = rule->out_state;
        head += rule->shift;
        ++step;
    }

    std::cout << "\n";
}



// DFS

bool skip_to_finish = false;
bool print_machine = false;

// Helper for printing
inline void WaitEnter() {
    std::cout << "...\n";

    std::string input;
    std::getline(std::cin, input);

    if (input == "p" || input == "print") {
        print_machine = true;
    }

    if (input == "s" || input == "skip") {
        skip_to_finish = true;
    }
}


void dfs() {
    std::stack<Node> frontier; // implemeted with stack
    frontier.push(INITIAL_NODE);

    if (FLAG_PRINT_INTERACTIVE) {
        std::cout << "----------------------- SEARCH PROCESS -----------------------\n" << std::endl;
        std::cout << "CONTROLS\n   ENTER -> advance one step\n   S -> skip to finish\n   P -> print machine trace\n" << std::endl;
    }

    while (!frontier.empty()) {
        Node node = std::move(frontier.top());
        frontier.pop();

        if (FLAG_PRINT_INTERACTIVE) {
            std::cout << "AT NODE:\n" << "   Rules:\n";
            for (const Rule& r : node.ruleset) {
                std::cout << "    (" << r.in_state << ", " << (int)r.in_symbol << ") -> "
                        << "write=" << (int)r.out_symbol
                        << "  next=" << r.out_state
                        << "  shift=" << (int)r.shift << std::endl;
            }
            std::cout << "   Situation: {state: " << node.tm_state << "; head: " << node.head << ";  ones_on_tape: "
                      <<  static_cast<int>(node.tape.size()) << "}\n";
        }

        // Execution loop 
        // aka searching state space of all possible unique turing machine executions
        int steps = 0;
        LoopDetector ld({});
        bool can_be_printed = false;
        while (true) {
            // HALT
            if (node.tm_state == NUM_STATES) {
                int ones = static_cast<int>(node.tape.size());
                if (ones > busy_beaver.second) {
                    busy_beaver = {node.ruleset, ones};
                }
                halters_count++;
                if (FLAG_PRINT_INTERACTIVE) std::cout << "   Verdict: Reaches HALT state, end execution\n" << std::endl;
                can_be_printed = true;
                break;
            }

            // OVER STEP LIMIT
            if (steps >= MAX_STEPS) {
                nonhalters_count++;
                if (FLAG_PRINT_INTERACTIVE) std::cout << "   Verdict: Exceed step limit -> branch end\n" << std::endl;
                break;
            }

            int8_t sym = read_tape(node.tape, node.head);
            const Rule* rule = find_rule(node.ruleset, node.tm_state, sym);

            // MISSING RULE
            if (!rule) {
                for (Node& child : branch(node))
                    frontier.push(std::move(child));
                if (FLAG_PRINT_INTERACTIVE) std::cout << "   Verdict: Reaches unknown situation -> create new braches\n" << std::endl;
                break;
            }

            // INFINITE DRIFT
            if (is_infinite_drift(*rule, node.head, node)) {
                nonhalters_count++;
                if (FLAG_PRINT_INTERACTIVE) std::cout << "   Verdict: Infinite drift -> branch end\n" << std::endl;
                break;
            }

            // APPLY RULE
            write_tape(node.tape, node.head, rule->out_symbol);
            node.tm_state = rule->out_state;
            node.head    += rule->shift;
            if (node.head < node.min_visited) node.min_visited = node.head;
            if (node.head > node.max_visited) node.max_visited = node.head;
            ++steps;

            // LOOP CHECK
            if (FLAG_NO_LOOP_DETECT) {
                if (is_looping(node, ld)) {
                    nonhalters_count++;
                    if (FLAG_PRINT_INTERACTIVE) std::cout << "   Verdict: Looping -> branch end\n" << std::endl;
                    break;
                }
            }
            
        }
        if (FLAG_PRINT_INTERACTIVE) {
            if (!skip_to_finish) WaitEnter();
            if (print_machine) {
                if (can_be_printed) {
                    print_trace(node.ruleset);
                } else {
                    std::cout << "Does not reach HALT in this node, cannot be printed" << std::endl;
                }
                std::cout << "\n press enter to continue" << std::endl;
                WaitEnter();
            }
            print_machine = false;
        }
    }
}



// Entry point

int main(int argc, char* argv[]) {
    // Arguments (flags)
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        
        if (arg.rfind("--states=", 0) == 0) { // Checks if arg starts with "--states="
            NUM_STATES = std::stoi(arg.substr(9));
        } 
        else if (arg == "--disable-n-states")      FLAG_ONLY_N_STATES = false;
        else if (arg == "--disable-mirror")        FLAG_NO_MIRROR = false;
        else if (arg == "--disable-rename")        FLAG_NO_RENAME = false;
        else if (arg == "--disable-loop-detect")   FLAG_NO_LOOP_DETECT = false;
        else if (arg == "--disable-print-interactive")         FLAG_PRINT_INTERACTIVE = false;
        else {
            std::cerr << "Unknown argument: " << arg << "\n";
            std::cerr << "Usage: " << argv[0]
            << " [--states=N] [--disable-n-states] [--disable-mirror] [--disable-rename] [--disable-loop-detect] [--disable-print-interactive]"
            << std::endl;
            return 1;
        }
    }

    std::cout << "Running BB" << NUM_STATES << " with flags:\n";
    std::cout << "  ONLY_N_STATES: " << (FLAG_ONLY_N_STATES ? "ON" : "OFF") << "\n";
    std::cout << "  NO_MIRROR:     " << (FLAG_NO_MIRROR ? "ON" : "OFF") << "\n";
    std::cout << "  NO_RENAME:     " << (FLAG_NO_RENAME ? "ON" : "OFF") << "\n";
    std::cout << "  NO_LOOP_DETECT:" << (FLAG_NO_LOOP_DETECT ? "ON" : "OFF") << "\n" << std::endl;

    dfs();

    std::cout << "Best Busy Beaver found:\n";
    std::cout << "  Ones on tape: " << busy_beaver.second << "\n";
    std::cout << "  Rules:\n";
    for (const Rule& r : busy_beaver.first) {
        std::cout << "    (" << r.in_state << ", " << (int)r.in_symbol << ") -> "
                  << "write=" << (int)r.out_symbol
                  << "  next=" << r.out_state
                  << "  shift=" << (int)r.shift << std::endl;
    }

    std::cout << "Halting TMs found: " << halters_count << std::endl;
    std::cout << "Non-halting TMs found: " << nonhalters_count << std::endl;
    std::cout << "Infinite drift detections: " << drift_detections << std::endl;
    std::cout << "Looping detections: " << loop_detections << std::endl;

    if (busy_beaver.second >= 0)
        std::cout << ANSI_BOLD << "\nShowing execution of BB Winner:" << ANSI_RESET << "\n" << std::endl;
        print_trace(busy_beaver.first);

    return 0;
}