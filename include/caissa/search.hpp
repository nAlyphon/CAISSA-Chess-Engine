#pragma once
#include "caissa/chess.hpp"
#include "caissa/nnue.hpp"
#include <atomic>
#include <chrono>
#include <functional>

namespace caissa {
inline constexpr int mate_score = 30000;
struct Evaluation { int material{}, placement{}, mobility{}, pawns{}, safety{}, tempo{}, total{}; };
Evaluation evaluate(const Position& position);
double entropy(const std::vector<double>& probabilities);
double renyi2(const std::vector<double>& probabilities);
double divergence(const std::vector<double>& a, const std::vector<double>& b);
std::vector<double> distribution(const std::vector<int>& scores, double temperature);

struct Limits {
    int depth{64}, multipv{1};
    std::uint64_t nodes{};
    std::chrono::milliseconds soft{}, hard{};
    bool entropy_mode{}, lmr{}, check_extension{}, aspiration{true};
    double temperature{80.0};
    const Network* network{};
    std::vector<Move> root_moves;
};
struct Line { int score{}; std::vector<Move> pv; };
struct Report {
    int depth{};
    std::uint64_t nodes{}, tt_probes{}, tt_hits{}, cutoffs{}, ms{};
    double shannon{}, renyi{}, information_gain{};
    std::vector<Line> lines;
};
struct Entry {
    Bits key{};
    Move move{};
    std::int16_t score{};
    std::int8_t depth{-1};
    std::uint8_t bound{}, generation{};
};
class Search {
public:
    explicit Search(int megabytes = 16);
    void resize(int megabytes);
    Report run(Position p, const Limits& limits, const std::atomic<bool>& stop,
               const std::function<void(const Report&)>& report = {});
private:
    static constexpr int max_ply = 112;
    struct Bucket { std::array<Entry, 4> entries{}; };
    struct Halt {};
    std::vector<Bucket> table_;
    std::array<std::array<Move, max_ply>, max_ply> pv_{};
    std::array<int,max_ply> pv_size_{};
    std::array<Accumulator,max_ply> accum_{};
    std::array<std::array<Move,2>,max_ply> killers_{};
    int history_[2][64][64]{};
    const std::atomic<bool>* stop_{};
    const Limits* limits_{};
    std::chrono::steady_clock::time_point start_;
    std::uint8_t generation_{};
    Report stats_;
    int node(Position&, int depth, int alpha, int beta, int ply, int extension_budget);
    int quiesce(Position&, int alpha, int beta, int ply);
    void visit();
    void order(const Position&, Moves&, Move, int ply) const;
    void set_pv(int ply, Move m);
    void move_accumulator(const Position&, Move, const Undo&, int ply);
    Entry* lookup(Bits key);
    void insert(Bits key, Move move, int score, int depth, int bound);
};
int reference_minimax(Position& position, int depth, int ply = 0);
} // namespace caissa
