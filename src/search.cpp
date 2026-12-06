#include "caissa/search.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace caissa {
namespace {
constexpr int value[] = {0, 100, 320, 335, 505, 950, 10000};
constexpr int phase_value[] = {0,0,1,1,2,4,0};
constexpr int infinity = 32000;
enum Bound { exact = 1, lower, upper };
int from_table(int score, int ply) {
    return score > 29000 ? score - ply : score < -29000 ? score + ply : score;
}
int to_table(int score, int ply) {
    return score > 29000 ? score + ply : score < -29000 ? score - ply : score;
}
Bits cache_key(const Position& p) {
    // Restrict TT reuse to equivalent reversible histories, including the draw clock.
    Bits result = (p.key ^ Bits(p.half)) * 0x9e3779b97f4a7c15ULL;
    const auto length = std::min(p.history.size(), std::size_t(p.half) + 1);
    for (std::size_t i = p.history.size() - length; i < p.history.size(); ++i)
        result = std::rotl(result, 11) ^ p.history[i];
    return result;
}
template<class Fn> int with_move(Position& p, Move m, Fn action) {
    Undo u; p.make(m,u);
    try { const int result = action(u); p.unmake(m,u); return result; }
    catch (...) { p.unmake(m,u); throw; }
}
} // namespace

Evaluation evaluate(const Position& p) {
    int phase = 0, middle = 0, ending = 0;
    Evaluation e;
    for (int c = 0; c < 2; ++c) {
        const int sign = c == p.side ? 1 : -1;
        const Bits own_pawns = p.of(c,pawn), enemy_pawns = p.of(c ^ 1,pawn);
        const int king_sq = p.king_square(c);
        const Bits ring = p.attacks(king,c,king_sq,p.all());
        e.safety += sign * 7 * std::popcount(ring & own_pawns);
        if (std::popcount(p.of(c,bishop)) >= 2) e.material += sign * 27;
        for (int t = pawn; t <= king; ++t) {
            Bits b = p.of(c,t);
            phase += phase_value[t] * std::popcount(b);
            while (b) {
                const int sq = std::countr_zero(b); b &= b - 1;
                const int file = sq % 8, rank = c == white ? sq / 8 : 7 - sq / 8;
                const int center = 14 - std::abs(2 * file - 7) - std::abs(2 * (sq / 8) - 7);
                if (t != king) e.material += sign * value[t];
                middle += sign * (t == king ? -3 * center : t == pawn ? 4 * rank + center : 2 * center);
                ending += sign * (t == king ? 4 * center : t == pawn ? 7 * rank + center : center);
                const Bits reach = p.attacks(t,c,sq,p.all());
                if (t >= knight && t <= queen) e.mobility += sign * 2 * std::popcount(reach & ~p.occupancy[c]);
                e.mobility += sign * std::popcount(reach & 0x0000001818000000ULL);
                const Bits column = 0x0101010101010101ULL << file;
                const Bits adjacent = (file ? column >> 1 : 0) | (file < 7 ? column << 1 : 0);
                if (t == pawn) {
                    if (!(own_pawns & adjacent)) e.pawns -= sign * 12;
                    if (std::popcount(own_pawns & column) > 1) e.pawns -= sign * 8;
                    const Bits forward = c == white ? (~Bits{0} << ((sq / 8 + 1) * 8)) :
                                         ((Bits{1} << ((sq / 8) * 8)) - 1);
                    if (!(enemy_pawns & (column | adjacent) & forward)) e.pawns += sign * (8 + 2 * rank * rank);
                    if (p.attacks(pawn,c ^ 1,sq,p.all()) & own_pawns) e.pawns += sign * 6;
                } else if (t == rook && !(own_pawns & column)) {
                    middle += sign * ((enemy_pawns & column) ? 12 : 20);
                }
            }
        }
    }
    phase = std::min(24, phase);
    e.placement = (phase * middle + (24 - phase) * ending) / 24;
    e.safety = e.safety * phase / 24;
    e.tempo = 8;
    e.total = e.material + e.placement + e.mobility + e.pawns + e.safety + e.tempo;
    return e;
}
std::vector<double> distribution(const std::vector<int>& scores, double temperature) {
    if (scores.empty()) return {};
    if (!(temperature > 0) || !std::isfinite(temperature)) throw std::invalid_argument("Invalid temperature");
    const auto best = *std::max_element(scores.begin(),scores.end());
    std::vector<double> p;
    double total = 0;
    for (int score : scores) {
        const double w = std::exp(std::max(-80.0, (double(score) - best) / temperature));
        p.push_back(w); total += w;
    }
    for (double& weight : p) weight /= total;
    return p;
}
double entropy(const std::vector<double>& p) {
    double h = 0;
    for (double x : p) if (x > 0) h -= x * std::log2(x);
    return h;
}
double renyi2(const std::vector<double>& p) {
    double squares = 0;
    for (double x : p) squares += x * x;
    return squares > 0 ? -std::log2(squares) : 0;
}
double divergence(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() != b.size()) throw std::invalid_argument("Distribution sizes differ");
    double d = 0;
    for (std::size_t i = 0; i < a.size(); ++i) if (a[i] > 0) {
        if (!(b[i] > 0)) return std::numeric_limits<double>::infinity();
        d += a[i] * std::log2(a[i] / b[i]);
    }
    return std::max(0.0,d);
}
Search::Search(int mb) { resize(mb); }
void Search::resize(int mb) {
    const auto count = std::size_t(std::clamp(mb,1,512)) * 1024 * 1024 / sizeof(Bucket);
    table_.assign(std::bit_floor(count), Bucket{});
}
Entry* Search::lookup(Bits key) {
    auto& entries = table_[key & (table_.size()-1)].entries;
    for (auto& e : entries) if (e.bound && e.key == key) return &e;
    return nullptr;
}
void Search::insert(Bits key, Move move, int score, int depth, int bound) {
    auto& entries = table_[key & (table_.size()-1)].entries;
    Entry* target = &entries.front();
    auto quality = [&](const Entry& e) { return e.depth + 3 * (e.bound == exact) -
        4 * std::uint8_t(generation_ - e.generation); };
    for (auto& e : entries) {
        if (e.bound && e.key == key) {
            if (e.depth > depth && bound != exact) return;
            target = &e; break;
        }
        if (quality(e) < quality(*target)) target = &e;
    }
    *target = {key,move,std::int16_t(score),std::int8_t(depth),std::uint8_t(bound),generation_};
}
void Search::visit() {
    if (stop_->load(std::memory_order_relaxed) || (limits_->nodes && stats_.nodes >= limits_->nodes) ||
        (limits_->hard.count() && std::chrono::steady_clock::now() - start_ >= limits_->hard)) throw Halt{};
    ++stats_.nodes;
}
void Search::order(const Position& p, Moves& moves, Move best, int ply) const {
    const auto score = [&](Move m) {
        if (m == best) return 1000000;
        const int attacker = type_of(p.board[m.from()]);
        if (m.tactical()) return 50000 + 8 * value[m.flag() == en_passant ? pawn : type_of(p.board[m.to()])]
            - value[attacker] + (m.flag() >= promotion ? value[m.promote()] : 0);
        if (m == killers_[ply][0]) return 40000;
        if (m == killers_[ply][1]) return 39999;
        return history_[p.side][m.from()][m.to()];
    };
    std::array<int,256> weights{};
    for (int i = 0; i < moves.size; ++i) weights[i] = score(moves.data[i]);
    for (int i = 1; i < moves.size; ++i) {
        int j = i;
        while (j > 0 && weights[j] > weights[j-1]) {
            std::swap(weights[j], weights[j-1]); std::swap(moves.data[j], moves.data[j-1]); --j;
        }
    }
}
void Search::set_pv(int ply, Move m) {
    pv_[ply][0] = m;
    std::copy_n(pv_[ply+1].begin(),pv_size_[ply+1],pv_[ply].begin()+1);
    pv_size_[ply] = 1 + pv_size_[ply+1];
}
void Search::move_accumulator(const Position& p, Move m, const Undo& u, int ply) {
    if (limits_->network) accum_[ply+1] = limits_->network->advance(p,m,u,accum_[ply]);
}
int Search::quiesce(Position& p, int alpha, int beta, int ply) {
    visit();
    pv_size_[ply] = 0;
    const bool check = p.checked();
    const auto legal = p.legal();
    if (!legal.size) return check ? -mate_score + ply : 0;
    if (p.automatic_draw()) return 0;
    int best = p.claimable_draw() ? 0 : -infinity;
    if (!check || ply >= max_ply - 2)
        best = std::max(best, limits_->network ? limits_->network->evaluate(accum_[ply],p.side) : evaluate(p).total);
    if (best >= beta || ply >= max_ply - 2) return best;
    alpha = std::max(alpha,best);
    Moves moves;
    for (Move m : legal) if (check || m.tactical()) moves.add(m);
    order(p,moves,{},ply);
    for (Move m : moves) {
        const int score = with_move(p,m,[&](const Undo& u) {
            move_accumulator(p,m,u,ply);
            return -quiesce(p,-beta,-alpha,ply+1);
        });
        if (score > best) { best = score; set_pv(ply,m); }
        if (score >= beta) { ++stats_.cutoffs; break; }
        alpha = std::max(alpha,score);
    }
    return best;
}
int Search::node(Position& p, int depth, int alpha, int beta, int ply, int extensions) {
    if (depth <= 0 || ply >= max_ply - 2) return quiesce(p,alpha,beta,ply);
    visit();
    pv_size_[ply] = 0;
    const bool check = p.checked();
    auto moves = p.legal();
    if (!moves.size) return check ? -mate_score + ply : 0;
    if (p.automatic_draw()) return 0;
    alpha = std::max(alpha, -mate_score + ply);
    beta = std::min(beta, mate_score - ply - 1);
    if (alpha >= beta) return alpha;
    const int original = alpha;
    const auto key = cache_key(p) ^ (Bits(extensions) * 0x517cc1b727220a95ULL);
    Move tt;
    ++stats_.tt_probes;
    if (const auto* e = lookup(key)) {
        ++stats_.tt_hits;
        tt = e->move;
        const int score = from_table(e->score,ply);
        if (beta == alpha + 1 && e->depth >= depth &&
            (e->bound == exact || (e->bound == lower && score >= beta) || (e->bound == upper && score <= alpha)))
            return score;
    }
    if (check && limits_->check_extension && extensions) { ++depth; --extensions; }
    order(p,moves,tt,ply);
    int best = p.claimable_draw() ? 0 : -infinity;
    if (best >= beta) return best;
    alpha = std::max(alpha,best);
    Move best_move;
    int tried = 0;
    for (Move m : moves) {
        const int score = with_move(p,m,[&](const Undo& u) {
            move_accumulator(p,m,u,ply);
            if (tried == 0) return -node(p,depth-1,-beta,-alpha,ply+1,extensions);
            if (limits_->lmr && depth >= 3 && tried >= 4 && !check && !m.tactical() && !p.checked()) {
                const int reduced = -node(p,depth-2,-alpha-1,-alpha,ply+1,extensions);
                if (reduced <= alpha) return reduced;
            }
            const int probe = -node(p,depth-1,-alpha-1,-alpha,ply+1,extensions);
            return probe > alpha && probe < beta ? -node(p,depth-1,-beta,-alpha,ply+1,extensions) : probe;
        });
        ++tried;
        if (score > best) { best = score; best_move = m; set_pv(ply,m); }
        if (score >= beta) {
            ++stats_.cutoffs;
            if (!m.tactical()) {
                if (m != killers_[ply][0]) { killers_[ply][1] = killers_[ply][0]; killers_[ply][0] = m; }
                auto& h = history_[p.side][m.from()][m.to()];
                const int gain = std::min(2048, depth * depth * 16);
                h += gain - h * gain / 16000;
            }
            break;
        }
        alpha = std::max(alpha,score);
    }
    insert(key,best_move,to_table(best,ply),depth,best >= beta ? lower : best <= original ? upper : exact);
    return best;
}
Report Search::run(Position p, const Limits& limits, const std::atomic<bool>& stop,
                   const std::function<void(const Report&)>& callback) {
    start_ = std::chrono::steady_clock::now();
    limits_ = &limits; stop_ = &stop; stats_ = {}; ++generation_;
    if (limits.network) accum_[0] = limits.network->refresh(p);
    for (auto& row : killers_) row = {};
    const auto legal = p.legal();
    std::vector<Move> moves;
    for (Move m : legal) if (limits.root_moves.empty() ||
        std::find(limits.root_moves.begin(),limits.root_moves.end(),m) != limits.root_moves.end())
        moves.push_back(m);
    if (moves.empty()) { stats_.lines.push_back({p.checked() ? -mate_score : 0,{}}); return stats_; }
    Report completed;
    completed.lines = {{0,{moves.front()}}};
    if (p.automatic_draw()) return completed;
    const auto root_identity = moves;
    std::vector<double> previous;
    std::vector<Line> prior;
    for (int depth = 1; depth <= std::min(100,limits.depth); ++depth) {
        try {
            std::vector<Line> lines;
            for (Move m : moves) {
                int alpha = -infinity, beta = infinity;
                auto old = std::find_if(prior.begin(),prior.end(),[m](const auto& line) { return line.pv.front() == m; });
                if (limits.aspiration && depth >= 3 && old != prior.end() && std::abs(old->score) < 29000) {
                    const int width = 32 + (limits.entropy_mode ? int(completed.shannon * 13) : 0);
                    alpha = old->score - width; beta = old->score + width;
                }
                auto search = [&](int lo, int hi) {
                    return with_move(p,m,[&](const Undo& u) {
                        move_accumulator(p,m,u,0);
                        return -node(p,depth-1,-hi,-lo,1,2);
                    });
                };
                int score = search(alpha,beta);
                if (score <= alpha || score >= beta) score = search(-infinity,infinity);
                Line l{score,{m}};
                l.pv.insert(l.pv.end(),pv_[1].begin(),pv_[1].begin()+pv_size_[1]);
                lines.push_back(std::move(l));
            }
            std::stable_sort(lines.begin(),lines.end(),[](const auto& a, const auto& b) { return a.score > b.score; });
            std::vector<int> scores;
            for (Move m : root_identity) {
                const auto line = std::find_if(lines.begin(),lines.end(),[m](const auto& l) { return l.pv.front() == m; });
                scores.push_back(line->score);
            }
            const auto probabilities = distribution(scores,limits.temperature);
            stats_.shannon = entropy(probabilities); stats_.renyi = renyi2(probabilities);
            stats_.information_gain = previous.empty() ? 0 : divergence(probabilities,previous);
            previous = probabilities;
            moves.clear(); for (const auto& l : lines) moves.push_back(l.pv.front());
            prior = lines;
            stats_.depth = depth;
            stats_.lines.assign(lines.begin(),lines.begin()+std::min(lines.size(),std::size_t(std::max(1,limits.multipv))));
            stats_.ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
            completed = stats_;
            if (callback) callback(completed);
            const double factor = limits.entropy_mode ?
                0.8 + 0.4 * completed.shannon / std::log2(double(std::max<std::size_t>(2,moves.size()))) : 1.0;
            if ((limits.soft.count() && double(completed.ms) >= double(limits.soft.count()) * factor) ||
                std::abs(lines.front().score) >= mate_score - depth) break;
        } catch (const Halt&) { break; }
    }
    completed.nodes = stats_.nodes; completed.tt_probes = stats_.tt_probes;
    completed.tt_hits = stats_.tt_hits; completed.cutoffs = stats_.cutoffs;
    completed.ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start_).count();
    return completed;
}
int reference_minimax(Position& p, int depth, int ply) {
    const auto moves = p.legal();
    if (!moves.size) return p.checked() ? -mate_score + ply : 0;
    if (p.automatic_draw()) return 0;
    int best = p.claimable_draw() ? 0 : -infinity;
    if (depth <= 0) return std::max(best,evaluate(p).total);
    for (Move m : moves) best = std::max(best,with_move(p,m,[&](const Undo&) { return -reference_minimax(p,depth-1,ply+1); }));
    return best;
}
} // namespace caissa
