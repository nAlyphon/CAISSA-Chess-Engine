#include "caissa/chess.hpp"
#include <iostream>
#include <random>
#include <stdexcept>

using namespace caissa;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() try {
    struct Sample { std::string_view fen; std::uint64_t nodes; };
    const Sample suite[] = {
        {start_fen, 8902},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 97862},
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 2812},
        {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 9467},
        {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 62379},
        {"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 89890},
    };
    for (const auto& fixture : suite) {
        Position p(fixture.fen);
        const auto actual = perft(p, 3);
        if (actual != fixture.nodes) {
            std::cerr << p.fen() << " expected " << fixture.nodes << " got " << actual << '\n';
            return 1;
        }
        require(p.fen() == fixture.fen && p.key == p.recompute_key(), "Perft changed position");
    }
    Position pinned_ep("k7/8/8/r4pPK/8/8/8/8 w - f6 0 2");
    require(!pinned_ep.parse_move("g5f6"), "Discovered check via en passant");
    require(pinned_ep.key == Position("k7/8/8/r4pPK/8/8/8/8 w - - 0 2").key,
            "Unavailable en passant must not change repetition key");
    Position legal_ep("k7/8/8/5pP1/8/8/8/7K w - f6 0 2");
    require(bool(legal_ep.parse_move("g5f6")), "En passant not generated");
    require(legal_ep.key != Position("k7/8/8/5pP1/8/8/8/7K w - - 0 2").key, "Legal en passant key");
    Position double_check("k3r3/8/8/8/1b6/8/3N4/4K3 w - - 0 1");
    require(double_check.checked(), "Missing double check");
    for (Move m : double_check.legal()) require(m.from() == 4, "Non-king move under double check");
    Position promotion_test("7k/P7/8/8/8/8/8/7K w - - 0 1");
    for (const char prom : {'n','b','r','q'})
        require(bool(promotion_test.parse_move(std::string("a7a8") + prom)), "Missing promotion");
    Position repetition;
    for (int i = 0; i < 4; ++i) {
        for (auto move : {"g1f3", "g8f6", "f3g1", "f6g8"}) {
            const auto m = repetition.parse_move(move);
            require(bool(m), "Missing repetition move");
            Undo u; repetition.make(m,u);
        }
        require(repetition.claimable_draw() == (i >= 1), "Threefold draw claim");
        require(repetition.automatic_draw() == (i == 3), "Fivefold automatic draw");
    }
    require(Position("7k/8/8/8/8/8/8/R6K w - - 100 51").claimable_draw(), "50-move claim");
    require(Position("7k/8/8/8/8/8/8/R6K w - - 150 76").automatic_draw(), "75-move draw");
    std::mt19937 rng(31);
    for (int game = 0; game < 48; ++game) {
        Position p;
        std::vector<std::pair<Move,Undo>> game_history;
        for (int ply = 0; ply < 95; ++ply) {
            auto moves = p.legal();
            if (!moves.size) break;
            const Move m = moves.data[rng() % unsigned(moves.size)];
            Undo u; p.make(m,u); game_history.emplace_back(m,u);
            require(p.key == p.recompute_key(), "Incremental key disagreement");
            require(Position(p.fen()).key == p.key, "FEN round-trip key");
        }
        for (auto it = game_history.rbegin(); it != game_history.rend(); ++it) p.unmake(it->first,it->second);
        require(p.fen() == start_fen && p.key == p.recompute_key() && p.history.size() == 1, "Undo mismatch");
    }
    std::cout << "Six published perft fixtures and rule/hash properties passed\n";
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
