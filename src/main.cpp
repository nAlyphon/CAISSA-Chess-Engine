#include "caissa/search.hpp"
#include <algorithm>
#include <charconv>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <syncstream>
#include <thread>

namespace {
using namespace caissa;
using namespace std::chrono;
long long number(std::string_view input, long long lo, long long hi) {
    long long value = 0;
    const auto [end,error] = std::from_chars(input.data(),input.data()+input.size(),value);
    if (error != std::errc{} || end != input.data()+input.size() || value < lo || value > hi)
        throw std::invalid_argument("Invalid numeric argument");
    return value;
}
std::vector<std::string> tokens(const std::string& line) {
    std::istringstream input(line);
    std::vector<std::string> result;
    for (std::string word; input >> word;) result.push_back(word);
    return result;
}
std::string join(const std::vector<std::string>& words, std::size_t first, std::size_t last) {
    std::string result;
    for (; first < last; ++first) { if (!result.empty()) result += ' '; result += words[first]; }
    return result;
}
void send(const std::string& line) { std::osyncstream(std::cout) << line << std::endl; }
void info(const Report& r) {
    for (std::size_t i = 0; i < r.lines.size(); ++i) {
        const auto& l = r.lines[i];
        std::ostringstream s;
        s << "info depth " << r.depth << " multipv " << i+1 << " score ";
        if (std::abs(l.score) > 29000) {
            const int moves = (mate_score - std::abs(l.score) + 1) / 2;
            s << "mate " << (l.score < 0 ? -moves : moves);
        } else s << "cp " << l.score;
        s << " nodes " << r.nodes << " time " << r.ms << " nps " << r.nodes * 1000 / std::max(r.ms, std::uint64_t(1))
          << " pv";
        for (auto m : l.pv) s << ' ' << m.uci();
        send(s.str());
    }
}
class Uci {
public:
    ~Uci() { halt(); }
    void loop() {
        for (std::string line; std::getline(std::cin,line);) {
            try { if (!command(tokens(line))) break; }
            catch (const std::exception& e) { send(std::string("info string ") + e.what()); }
        }
        halt();
    }
private:
    bool command(const std::vector<std::string>& w) {
        if (w.empty()) return true;
        if (w[0] == "uci") {
            send("id name CAISSA 0.1.0\nid author nAlyphon\n"
                 "option name Hash type spin default 16 min 1 max 512\n"
                 "option name MultiPV type spin default 1 min 1 max 16\n"
                 "option name Entropy type check default false\n"
                 "option name EntropyTemperature type spin default 80 min 1 max 2000\n"
                 "option name LMR type check default false\n"
                 "option name CheckExtension type check default false\n"
                 "option name Aspiration type check default true\n"
                 "option name EvalMode type combo default Classical var Classical var NNUE\n"
                 "option name EvalFile type string default <empty>\n"
                 "option name Ponder type check default false\nuciok");
        } else if (w[0] == "isready") send("readyok");
        else if (w[0] == "quit") return false;
        else if (w[0] == "stop" || w[0] == "ponderhit") halt();
        else if (w[0] == "ucinewgame") { halt(); engine_.resize(hash_); position_ = Position(); }
        else if (w[0] == "setoption") option(w);
        else if (w[0] == "position") position(w);
        else if (w[0] == "go") go(w);
        return true;
    }
    void halt() {
        {
            std::lock_guard lock(mutex_);
            stop_.store(true, std::memory_order_relaxed);
            hold_ = false;
        }
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    void option(const std::vector<std::string>& w) {
        if (w.size() < 5 || w[1] != "name" || w[3] != "value") throw std::invalid_argument("Invalid setoption");
        halt();
        const auto& key = w[2]; const auto& v = w[4];
        if (key == "EvalFile") {
            network_ = std::make_unique<Network>(join(w,4,w.size()));
            if (config_.network) config_.network = network_.get();
            engine_.resize(hash_);
        } else if (key == "EvalMode") {
            if (v == "NNUE" && !network_) throw std::invalid_argument("Load EvalFile before selecting NNUE");
            if (v != "Classical" && v != "NNUE") throw std::invalid_argument("Unknown evaluation mode");
            config_.network = v == "NNUE" ? network_.get() : nullptr;
            engine_.resize(hash_);
        } else if (key == "Hash") { hash_ = int(number(v,1,512)); engine_.resize(hash_); }
        else if (key == "MultiPV") config_.multipv = int(number(v,1,16));
        else if (key == "EntropyTemperature") config_.temperature = double(number(v,1,2000));
        else {
            if (v != "true" && v != "false") throw std::invalid_argument("Expected true or false");
            const bool enabled = v == "true";
            if (key == "Entropy") config_.entropy_mode = enabled;
            else if (key == "LMR") { config_.lmr = enabled; engine_.resize(hash_); }
            else if (key == "CheckExtension") { config_.check_extension = enabled; engine_.resize(hash_); }
            else if (key == "Aspiration") config_.aspiration = enabled;
            else if (key != "Ponder") throw std::invalid_argument("Unknown option");
        }
    }
    void position(const std::vector<std::string>& w) {
        halt();
        if (w.size() < 2) throw std::invalid_argument("Missing position");
        std::size_t i = 2;
        Position p;
        if (w[1] == "fen" && w.size() >= 8) { p = Position(join(w,2,8)); i = 8; }
        else if (w[1] != "startpos") throw std::invalid_argument("Invalid position");
        if (i < w.size() && w[i++] != "moves") throw std::invalid_argument("Expected moves");
        for (; i < w.size(); ++i) {
            const Move m = p.parse_move(w[i]);
            if (!m) throw std::invalid_argument("Illegal position move: " + w[i]);
            Undo u; p.make(m,u);
        }
        position_ = std::move(p);
    }
    void go(const std::vector<std::string>& w) {
        halt();
        Limits limits = config_;
        long long time[2]{-1,-1}, inc[2]{}, move_time = 0, to_go = 30;
        bool infinite = false, ponder = false;
        for (std::size_t i = 1; i < w.size(); ++i) {
            const auto& key = w[i];
            if (key == "infinite") { infinite = true; continue; }
            if (key == "ponder") { ponder = true; continue; }
            if (key == "searchmoves") {
                if (i + 1 == w.size()) throw std::invalid_argument("Expected at least one root move");
                while (i + 1 < w.size()) {
                    if (const auto m = position_.parse_move(w[i+1]); m) { limits.root_moves.push_back(m); ++i; }
                    else break;
                }
                if (limits.root_moves.empty()) throw std::invalid_argument("Invalid root move restriction");
                continue;
            }
            if (++i == w.size()) throw std::invalid_argument("Missing go option value");
            const auto n = number(w[i],0,1000000000);
            if (key == "depth") limits.depth = int(std::clamp(n,1LL,100LL));
            else if (key == "nodes") limits.nodes = std::uint64_t(std::max(1LL,n));
            else if (key == "mate") limits.depth = int(std::clamp(2*n,1LL,100LL));
            else if (key == "movetime") move_time = std::max(1LL,n);
            else if (key == "wtime" || key == "btime") time[key[0]=='b'] = n;
            else if (key == "winc" || key == "binc") inc[key[0]=='b'] = n;
            else if (key == "movestogo") to_go = std::max(1LL,n);
            else throw std::invalid_argument("Unknown go option: " + key);
        }
        if (!ponder && !infinite) {
            if (move_time) { limits.hard = milliseconds(move_time); limits.soft = milliseconds(std::max(1LL,move_time*8/10)); }
            else if (const auto clock = time[position_.side]; clock >= 0) {
                const auto usable = std::max(1LL,clock-15);
                const auto soft = std::clamp(usable/to_go + inc[position_.side]*3/4,1LL,usable);
                limits.soft = milliseconds(soft); limits.hard = milliseconds(std::min(usable,soft*3));
            }
        }
        stop_.store(false,std::memory_order_relaxed);
        hold_ = ponder || infinite;
        worker_ = std::thread([this, limits, p = position_]() mutable {
            try {
                const Report result = engine_.run(std::move(p),limits,stop_,info);
                std::unique_lock lock(mutex_);
                wake_.wait(lock,[this] { return !hold_; });
                lock.unlock();
                const auto& pv = result.lines.front().pv;
                send("bestmove " + (pv.empty() ? std::string("0000") : pv[0].uci()) +
                     (pv.size() > 1 ? " ponder " + pv[1].uci() : ""));
            } catch (const std::exception& e) { send(std::string("info string ") + e.what()); send("bestmove 0000"); }
        });
    }
    Position position_;
    Search engine_;
    std::unique_ptr<Network> network_;
    Limits config_;
    int hash_{16};
    std::atomic<bool> stop_{false};
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool hold_{};
};
void dataset(int games, unsigned seed) {
    std::mt19937 rng(seed);
    std::cout << "game,cp,outcome,fen\n";
    for (int game = 0; game < games; ++game) {
        Position p;
        std::vector<std::pair<std::string,int>> positions;
        std::string outcome;
        for (int ply = 0; ply < 112; ++ply) {
            const auto moves = p.legal();
            if (!moves.size) { outcome = p.checked() ? (p.side == white ? "-1" : "1") : "0"; break; }
            if (p.automatic_draw()) { outcome = "0"; break; }
            if (ply >= 8 && ply % 2 == game % 2)
                positions.emplace_back(p.fen(),(p.side == white ? 1 : -1) * evaluate(p).total);
            Move choice;
            if (ply < 10 || rng() % 8 == 0) choice = moves.data[rng() % unsigned(moves.size)];
            else {
                int best = -32000;
                for (Move m : moves) {
                    Undo u; p.make(m,u);
                    const int score = -evaluate(p).total + int(rng() % 45);
                    p.unmake(m,u);
                    if (score > best) { best = score; choice = m; }
                }
            }
            Undo u; p.make(choice,u);
        }
        for (const auto& [fen,score] : positions)
            std::cout << game << ',' << score << ',' << outcome << ',' << fen << '\n';
    }
}
void verify_network(const Network& network) {
    std::size_t checks = 0;
    auto verify_moves = [&](Position& p) {
        const auto initial = network.refresh(p);
        for (auto m : p.legal()) {
            Undo u; p.make(m,u);
            if (network.advance(p,m,u,initial) != network.refresh(p))
                throw std::logic_error("Incremental NNUE mismatch");
            p.unmake(m,u);
            ++checks;
        }
    };
    for (auto fen : {
        "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
        "k7/8/8/5pP1/8/8/8/7K w - f6 0 2",
        "1r5k/P7/8/8/8/8/8/7K w - - 0 1",
    }) { Position p(fen); verify_moves(p); }
    std::mt19937 rng(59);
    for (int game = 0; game < 12; ++game) {
        Position p;
        for (int ply = 0; ply < 32; ++ply) {
            verify_moves(p);
            const auto moves = p.legal();
            if (!moves.size) break;
            Undo u; p.make(moves.data[rng() % unsigned(moves.size)],u);
        }
    }
    std::cout << "Verified " << checks << " incremental neural transitions\n";
}
} // namespace
int main(int argc, char** argv) try {
    if (argc == 1) { Uci u; u.loop(); return 0; }
    const std::string_view mode = argv[1];
    if (mode == "verify-network" && argc == 3) {
        verify_network(Network(argv[2]));
        return 0;
    }
    if (mode == "moves-stdin" && argc == 2) {
        for (std::string fen; std::getline(std::cin,fen);) {
            try {
                Position p(fen);
                for (auto m : p.legal()) std::cout << m.uci() << ' ';
                std::cout << std::endl;
            } catch (const std::exception& e) { std::cout << "error " << e.what() << std::endl; }
        }
        return 0;
    }
    if (mode == "dataset" && (argc == 3 || argc == 4)) {
        dataset(int(number(argv[2],1,10000)), argc == 4 ? unsigned(number(argv[3],0,4294967295LL)) : 2026);
        return 0;
    }
    if (mode == "moves" && argc <= 3) {
        Position p(argc == 3 ? std::string_view(argv[2]) : start_fen);
        for (auto m : p.legal()) std::cout << m.uci() << '\n';
        return 0;
    }
    if ((mode == "perft" || mode == "bench" || mode == "research") && argc >= 3 && argc <= 5) {
        Position p(argc >= 4 ? std::string_view(argv[3]) : start_fen);
        const auto n = number(argv[2],1,mode == "perft" ? 6 : mode == "bench" ? 50 : 100000000);
        const auto start = steady_clock::now();
        if (mode == "perft") {
            const auto nodes = perft(p,int(n));
            std::cout << "{\"nodes\":" << nodes << ",\"seconds\":" << duration<double>(steady_clock::now()-start).count() << "}\n";
        } else {
            Limits config;
            if (mode == "research") { config.nodes = std::uint64_t(n); config.entropy_mode = argc == 5 && std::string_view(argv[4]) == "entropy"; }
            else config.depth = int(n);
            std::atomic<bool> stop{false};
            Search search;
            const auto r = search.run(p,config,stop);
            std::cout << "{\"move\":\"" << (r.lines.front().pv.empty() ? "0000" : r.lines.front().pv.front().uci())
                      << "\",\"score\":" << r.lines.front().score << ",\"depth\":" << r.depth << ",\"nodes\":" << r.nodes
                      << ",\"tt_probes\":" << r.tt_probes << ",\"tt_hits\":" << r.tt_hits << ",\"cutoffs\":" << r.cutoffs
                      << ",\"entropy\":" << r.shannon << ",\"renyi2\":" << r.renyi << ",\"kl\":" << r.information_gain
                      << ",\"seconds\":" << duration<double>(steady_clock::now()-start).count()
                      << ",\"pv\":[";
            bool first = true;
            for (auto m : r.lines.front().pv) {
                if (!first) std::cout << ',';
                first = false; std::cout << '"' << m.uci() << '"';
            }
            std::cout << "]}\n";
        }
        return 0;
    }
    throw std::invalid_argument("Usage: caissa [moves [FEN] | perft DEPTH [FEN] | bench DEPTH [FEN] | research NODES [FEN] [entropy]]");
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
