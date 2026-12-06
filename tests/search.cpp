#include "caissa/search.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace caissa;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() try {
    Search search(2);
    std::atomic<bool> stop{false};
    Limits limits;
    limits.depth = 3; limits.multipv = 3;
    Position p("7k/5Q2/6K1/8/8/8/8/8 w - - 0 1");
    const auto result = search.run(p,limits,stop);
    require(result.lines[0].score == mate_score-1, "Missed mate in one");
    require(reference_minimax(p,1) == result.lines[0].score, "Minimax mate mismatch");
    for (const auto& line : result.lines) {
        Position copy = p;
        for (auto m : line.pv) {
            require(copy.parse_move(m.uci()) == m, "Illegal PV move");
            Undo u; copy.make(m,u);
        }
    }
    const auto probabilities = distribution({50,50,50,50},80);
    require(std::abs(entropy(probabilities)-2) < 1e-12 && std::abs(renyi2(probabilities)-2) < 1e-12,
            "Uniform entropy");
    require(divergence(probabilities,probabilities) == 0, "Identical KL divergence");
    require(distribution({29999,100},80).front() > .999, "Mate score must dominate");
    const auto stalemate = search.run(Position("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"),limits,stop);
    require(stalemate.lines[0].score == 0 && stalemate.lines[0].pv.empty(), "Stalemate");
    limits.nodes = 700;
    limits.depth = 40;
    const auto budget = search.run(Position(),limits,stop);
    require(budget.nodes <= 700 && !budget.lines[0].pv.empty(), "Node budget or fallback");
    stop.store(true);
    const auto interrupted = search.run(Position(),limits,stop);
    require(interrupted.nodes == 0 && !interrupted.lines[0].pv.empty(), "Interrupted fallback");
    std::cout << "Search, mate, PV, entropy and limits passed\n";
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
