#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace caissa {
using Bits = std::uint64_t;
enum Color : int { white, black };
enum Type : int { empty, pawn, knight, bishop, rook, queen, king };
enum Flag : int { quiet, capture, double_push, en_passant, castle, promotion, promotion_capture };
constexpr int piece(int color, int type) { return 6 * color + type; }
constexpr int type_of(int p) { return p == 0 ? 0 : (p - 1) % 6 + 1; }
constexpr int color_of(int p) { return (p - 1) / 6; }
constexpr Bits bit(int sq) { return Bits{1} << sq; }
inline constexpr std::string_view start_fen =
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

struct Move {
    std::uint16_t code{};
    constexpr Move() = default;
    constexpr Move(int from, int to, int flag = quiet, int promote = knight)
        : code(static_cast<std::uint16_t>(from | (to << 6) |
                 ((flag >= promotion ? 8 + 4 * (flag - promotion) + promote - knight : flag) << 12))) {}
    int from() const { return code & 63; }
    int to() const { return (code >> 6) & 63; }
    int flag() const { const int kind = code >> 12; return kind < 8 ? kind : promotion + (kind - 8) / 4; }
    int promote() const { return knight + ((code >> 12) & 3); }
    bool tactical() const { return flag() == capture || flag() == en_passant || flag() >= promotion; }
    explicit operator bool() const { return code != 0; }
    bool operator==(const Move&) const = default;
    std::string uci() const;
};
static_assert(sizeof(Move) == 2);

struct Moves {
    std::array<Move, 256> data{};
    int size{};
    Move* begin() { return data.data(); }
    Move* end() { return begin() + size; }
    const Move* begin() const { return data.data(); }
    const Move* end() const { return begin() + size; }
    void add(Move m);
};

struct Undo {
    Bits key{};
    int moved{}, captured{}, captured_square{}, rights{}, ep{}, half{}, full{};
};

struct Position {
    std::array<Bits, 12> pieces{};
    std::array<Bits, 2> occupancy{};
    std::array<std::uint8_t, 64> board{};
    int side{}, rights{}, ep{-1}, half{}, full{1};
    Bits key{};
    std::vector<Bits> history;

    explicit Position(std::string_view fen = start_fen);
    std::string fen() const;
    Bits all() const { return occupancy[0] | occupancy[1]; }
    Bits of(int color, int type) const { return pieces[piece(color, type) - 1]; }
    Bits attacks(int type, int color, int square, Bits occupied) const;
    Bits attackers(int square, int color, Bits occupied, Bits omit = 0) const;
    int king_square(int color) const;
    bool checked() const;
    Bits pinned(int color) const;
    Moves legal(bool tactical_only = false);
    Move parse_move(std::string_view uci);
    void make(Move move, Undo& undo);
    void unmake(Move move, const Undo& undo);
    Bits recompute_key() const;
    int repetitions() const;
    bool dead() const;
    bool claimable_draw() const { return half >= 100 || repetitions() >= 3; }
    bool automatic_draw() const { return half >= 150 || repetitions() >= 5 || dead(); }

private:
    Moves pseudo(bool tactical_only) const;
    void put(int sq, int p);
    int remove(int sq);
    int ep_file() const;
};

std::uint64_t perft(Position& position, int depth);
} // namespace caissa
