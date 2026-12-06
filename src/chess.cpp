#include "caissa/chess.hpp"
#include <bit>
#include <charconv>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

namespace caissa {
namespace {
constexpr std::string_view letters = " PNBRQKpnbrqk";
constexpr int directions[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
constexpr int jumps[8][2] = {{1,2},{2,1},{1,-2},{2,-1},{-1,2},{-2,1},{-1,-2},{-2,-1}};
bool inside(int f, int r) { return (f | r) >= 0 && f < 8 && r < 8; }
int take(Bits& b) { const int sq = std::countr_zero(b); b &= b - 1; return sq; }
Bits slide(int sq, int first, int last, Bits occupied, bool interior = false) {
    Bits result = 0;
    for (int d = first; d < last; ++d) {
        const auto [df, dr] = directions[d];
        for (int f = sq % 8 + df, r = sq / 8 + dr; inside(f, r); f += df, r += dr) {
            if (interior && !inside(f + df, r + dr)) break;
            const Bits b = bit(8 * r + f);
            result |= b;
            if (occupied & b) break;
        }
    }
    return result;
}
unsigned compress(Bits value, Bits mask) {
    unsigned index = 0, digit = 1;
    while (mask) {
        const Bits b = mask & (0 - mask);
        if (value & b) index |= digit;
        mask ^= b;
        digit <<= 1;
    }
    return index;
}
struct Slider {
    Bits mask{};
    Bits magic{};
    int shift{};
    std::vector<Bits> table;
    void init(int sq, int first, int last) {
        mask = slide(sq, first, last, 0, true);
        shift = 64 - std::popcount(mask);
        const auto size = std::size_t{1} << (64-shift);
        table.resize(size);
        std::vector<Bits> occupancy(size), attacks(size), result(size);
        std::vector<unsigned> seen(size);
        Bits subset = 0;
        do {
            const auto idx = compress(subset, mask);
            occupancy[idx] = subset;
            attacks[idx] = slide(sq, first, last, subset);
            subset = (subset - mask) & mask;
        } while (subset);
        Bits seed = 0x729d15bf57123ebdULL ^ Bits(13 * (sq + 1) + first);
        auto next = [&] {
            seed ^= seed >> 12; seed ^= seed << 25; seed ^= seed >> 27;
            return seed * 2685821657736338717ULL;
        };
        // A collision is valid only when both occupancies yield the same attack set.
        for (unsigned attempt = 1; attempt <= 150000; ++attempt) {
            Bits candidate = next();
            candidate &= next();
            candidate &= next();
            if (std::popcount((candidate * mask) & 0xff00000000000000ULL) < 6) continue;
            bool valid = true;
            for (std::size_t i = 0; i < size; ++i) {
                const auto key = (occupancy[i] * candidate) >> shift;
                if (seen[key] == attempt && result[key] != attacks[i]) { valid = false; break; }
                seen[key] = attempt; result[key] = attacks[i];
            }
            if (valid) { magic = candidate; table = std::move(result); return; }
        }
        table = std::move(attacks);
    }
    Bits get(Bits occ) const { return table[magic ? ((occ & mask) * magic) >> shift : compress(occ, mask)]; }
};
struct Tables {
    Bits keys[13][64]{}, castle_keys[16]{}, ep_keys[8]{}, turn{};
    Bits knights[64]{}, kings[64]{}, pawns[2][64]{};
    Slider rooks[64], bishops[64];
    Tables() {
        Bits state = 0x48f175ce34aaae39ULL;
        auto next = [&] {
            Bits z = (state += 0x9e3779b97f4a7c15ULL);
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            return z ^ (z >> 31);
        };
        for (auto& row : keys) for (auto& item : row) item = next();
        for (auto& item : castle_keys) item = next();
        for (auto& item : ep_keys) item = next();
        turn = next();
        for (int sq = 0; sq < 64; ++sq) {
            const int f = sq % 8, r = sq / 8;
            for (const auto& [df, dr] : jumps) if (inside(f + df, r + dr))
                knights[sq] |= bit(8 * (r + dr) + f + df);
            for (const auto& [df, dr] : directions) if (inside(f + df, r + dr))
                kings[sq] |= bit(8 * (r + dr) + f + df);
            for (int c = 0; c < 2; ++c) for (int df : {-1, 1}) {
                const int nr = r + (c == white ? 1 : -1);
                if (inside(f + df, nr)) pawns[c][sq] |= bit(8 * nr + f + df);
            }
            rooks[sq].init(sq, 0, 4);
            bishops[sq].init(sq, 4, 8);
        }
    }
};
const Tables& tables() { static const Tables value; return value; }
int square(std::string_view name) {
    if (name.size() != 2 || name[0] < 'a' || name[0] > 'h' || name[1] < '1' || name[1] > '8')
        throw std::invalid_argument("Invalid square");
    return name[0] - 'a' + 8 * (name[1] - '1');
}
std::string name(int sq) { return {char('a' + sq % 8), char('1' + sq / 8)}; }
int clock_value(const std::string& field, int minimum) {
    int n = 0;
    const auto [ptr, error] = std::from_chars(field.data(), field.data() + field.size(), n);
    if (error != std::errc{} || ptr != field.data() + field.size() || n < minimum || n > 1000000)
        throw std::invalid_argument("Invalid FEN counter");
    return n;
}
int remove_rights(int sq) {
    switch (sq) {
    case 0: return 2; case 4: return 3; case 7: return 1;
    case 56: return 8; case 60: return 12; case 63: return 4;
    default: return 0;
    }
}
} // namespace

std::string Move::uci() const {
    if (!*this) return "0000";
    auto result = name(from()) + name(to());
    if (flag() >= promotion) result += letters[piece(black, promote())];
    return result;
}
void Moves::add(Move m) {
    if (size == int(data.size())) throw std::logic_error("Move buffer exhausted");
    data[size++] = m;
}
Position::Position(std::string_view fen) {
    std::istringstream input{std::string(fen)};
    std::string placement, turn, castling, passed, half_field, full_field, extra;
    if (!(input >> placement >> turn >> castling >> passed >> half_field >> full_field) || input >> extra)
        throw std::invalid_argument("FEN requires six fields");
    int r = 7, f = 0;
    for (char c : placement) {
        if (c == '/') {
            if (f != 8 || r == 0) throw std::invalid_argument("Invalid FEN board");
            --r; f = 0;
        } else if (c >= '1' && c <= '8') {
            f += c - '0';
            if (f > 8) throw std::invalid_argument("Invalid FEN rank");
        } else {
            const auto code = letters.find(c);
            if (code == 0 || code == letters.npos || f >= 8 ||
                ((r == 0 || r == 7) && type_of(int(code)) == pawn))
                throw std::invalid_argument("Invalid FEN piece");
            put(8 * r + f++, int(code));
        }
    }
    if (r != 0 || f != 8 || std::popcount(of(0, king)) != 1 || std::popcount(of(1, king)) != 1 ||
        std::popcount(occupancy[0]) > 16 || std::popcount(occupancy[1]) > 16 ||
        std::popcount(of(0, pawn)) > 8 || std::popcount(of(1, pawn)) > 8)
        throw std::invalid_argument("Invalid FEN material or board");
    if (turn != "w" && turn != "b") throw std::invalid_argument("Invalid FEN side");
    side = turn == "b";
    if (castling != "-") for (char c : castling) {
        const auto index = std::string_view("KQkq").find(c);
        if (index >= 4 || (rights & (1 << index))) throw std::invalid_argument("Invalid castling rights");
        const int offset = index >= 2 ? 56 : 0, color = index >= 2 ? black : white;
        if (board[offset + 4] != piece(color, king) ||
            board[offset + ((index & 1) ? 0 : 7)] != piece(color, rook))
            throw std::invalid_argument("Missing castling piece");
        rights |= 1 << index;
    }
    if (passed != "-") {
        ep = square(passed);
        const int step = side == white ? 8 : -8;
        if (ep / 8 != (side == white ? 5 : 2) || board[ep] || board[ep + step] ||
            board[ep - step] != piece(side ^ 1, pawn))
            throw std::invalid_argument("Invalid en passant target");
    }
    half = clock_value(half_field, 0);
    full = clock_value(full_field, 1);
    if (attackers(king_square(side ^ 1), side, all()))
        throw std::invalid_argument("Side not to move is in check");
    key = recompute_key();
    history.reserve(256);
    history.push_back(key);
}
std::string Position::fen() const {
    std::string result;
    for (int r = 7; r >= 0; --r) {
        int gap = 0;
        for (int f = 0; f < 8; ++f) {
            const auto p = board[8 * r + f];
            if (!p) { ++gap; continue; }
            if (gap) result += char('0' + gap);
            gap = 0;
            result += letters[p];
        }
        if (gap) result += char('0' + gap);
        if (r) result += '/';
    }
    result += side ? " b " : " w ";
    if (!rights) result += '-';
    else for (int i = 0; i < 4; ++i) if (rights & (1 << i)) result += "KQkq"[i];
    return result + " " + (ep < 0 ? "-" : name(ep)) + " " + std::to_string(half) + " " + std::to_string(full);
}
void Position::put(int sq, int p) {
    board[sq] = static_cast<std::uint8_t>(p);
    pieces[p-1] |= bit(sq);
    occupancy[color_of(p)] |= bit(sq);
    key ^= tables().keys[p][sq];
}
int Position::remove(int sq) {
    const int p = board[sq];
    if (p) {
        board[sq] = 0;
        pieces[p-1] ^= bit(sq);
        occupancy[color_of(p)] ^= bit(sq);
        key ^= tables().keys[p][sq];
    }
    return p;
}
int Position::king_square(int color) const { return std::countr_zero(of(color, king)); }
Bits Position::attacks(int type, int color, int sq, Bits occ) const {
    const auto& t = tables();
    switch (type) {
    case pawn: return t.pawns[color][sq];
    case knight: return t.knights[sq];
    case king: return t.kings[sq];
    case rook: return t.rooks[sq].get(occ);
    case bishop: return t.bishops[sq].get(occ);
    case queen: return t.rooks[sq].get(occ) | t.bishops[sq].get(occ);
    default: return 0;
    }
}
Bits Position::attackers(int sq, int color, Bits occ, Bits omit) const {
    return ~omit & ((attacks(pawn, color ^ 1, sq, occ) & of(color, pawn)) |
           (attacks(knight, color, sq, occ) & of(color, knight)) |
           (attacks(king, color, sq, occ) & of(color, king)) |
           (attacks(bishop, color, sq, occ) & (of(color, bishop) | of(color, queen))) |
           (attacks(rook, color, sq, occ) & (of(color, rook) | of(color, queen))));
}
bool Position::checked() const { return attackers(king_square(side), side ^ 1, all()) != 0; }
Bits Position::pinned(int color) const {
    Bits result = 0, own = occupancy[color] & ~of(color, king);
    const int sq = king_square(color);
    const Bits old = attackers(sq, color ^ 1, all());
    while (own) {
        const Bits blocker = bit(take(own));
        if (attackers(sq, color ^ 1, all() ^ blocker) & ~old) result |= blocker;
    }
    return result;
}
int Position::ep_file() const {
    if (ep < 0) return -1;
    const int step = side == white ? 8 : -8;
    const Bits victim = bit(ep - step);
    Bits pawns = attacks(pawn, side ^ 1, ep, all()) & of(side, pawn);
    while (pawns) {
        const Bits from = bit(take(pawns));
        const Bits occ = (all() & ~(from | victim)) | bit(ep);
        if (!attackers(king_square(side), side ^ 1, occ, victim)) return ep % 8;
    }
    return -1;
}
Bits Position::recompute_key() const {
    const auto& t = tables();
    Bits result = t.castle_keys[rights] ^ (side ? t.turn : 0);
    for (int sq = 0; sq < 64; ++sq) if (board[sq]) result ^= t.keys[board[sq]][sq];
    if (const int file = ep_file(); file >= 0) result ^= t.ep_keys[file];
    return result;
}
Moves Position::pseudo(bool tactical_only) const {
    Moves result;
    const Bits occupied = all(), own = occupancy[side], enemy = occupancy[side ^ 1];
    const int step = side == white ? 8 : -8;
    Bits pawns = of(side, pawn);
    while (pawns) {
        const int from = take(pawns), to = from + step;
        const bool promotes = to / 8 == (side == white ? 7 : 0);
        if (!board[to]) {
            if (promotes) for (int p = knight; p <= queen; ++p) result.add(Move(from,to,promotion,p));
            else if (!tactical_only) {
                result.add(Move(from,to));
                if (from / 8 == (side == white ? 1 : 6) && !board[to + step])
                    result.add(Move(from,to + step,double_push));
            }
        }
        Bits targets = attacks(pawn, side, from, occupied) & (enemy | (ep < 0 ? 0 : bit(ep)));
        while (targets) {
            const int dst = take(targets);
            if (dst == ep) result.add(Move(from,dst,en_passant));
            else if (promotes) for (int p = knight; p <= queen; ++p) result.add(Move(from,dst,promotion_capture,p));
            else result.add(Move(from,dst,capture));
        }
    }
    for (int type = knight; type <= king; ++type) {
        Bits locations = of(side,type);
        while (locations) {
            const int from = take(locations);
            Bits destinations = attacks(type,side,from,occupied) & (tactical_only ? enemy : ~own);
            while (destinations) {
                const int to = take(destinations);
                result.add(Move(from,to, board[to] ? capture : quiet));
            }
        }
    }
    if (!tactical_only && rights && !checked()) {
        const int from = side == white ? 4 : 60;
        const Bits occ = occupied ^ bit(from);
        if ((rights & (1 << (side * 2))) && !board[from+1] && !board[from+2] &&
            !attackers(from+1, side ^ 1, occ))
            result.add(Move(from, from+2, castle));
        if ((rights & (2 << (side * 2))) && !board[from-1] && !board[from-2] && !board[from-3] &&
            !attackers(from-1, side ^ 1, occ))
            result.add(Move(from, from-2, castle));
    }
    return result;
}
Moves Position::legal(bool tactical_only) {
    Moves result;
    const int moving = side;
    const Bits checkers = attackers(king_square(moving), moving ^ 1, all());
    for (Move m : pseudo(tactical_only)) {
        if (std::popcount(checkers) > 1 && type_of(board[m.from()]) != king) continue;
        Undo undo;
        make(m, undo);
        const bool safe = !attackers(king_square(moving), side, all());
        unmake(m, undo);
        if (safe) result.add(m);
    }
    return result;
}
Move Position::parse_move(std::string_view input) {
    for (Move m : legal()) if (m.uci() == input) return m;
    return {};
}
void Position::make(Move m, Undo& u) {
    const auto& t = tables();
    u = {key, board[m.from()], 0, m.to(), rights, ep, half, full};
    key ^= t.castle_keys[rights] ^ t.turn;
    if (const int file = ep_file(); file >= 0) key ^= t.ep_keys[file];
    const int step = side == white ? 8 : -8;
    if (m.flag() == en_passant) u.captured_square -= step;
    u.captured = remove(u.captured_square);
    remove(m.from());
    put(m.to(), m.flag() >= promotion ? piece(side,m.promote()) : u.moved);
    if (m.flag() == castle) {
        const bool right = m.to() > m.from();
        const int rook_origin = m.from() + (right ? 3 : -4);
        put(m.from() + (right ? 1 : -1), remove(rook_origin));
    }
    rights &= ~(remove_rights(m.from()) | remove_rights(m.to()));
    ep = m.flag() == double_push ? m.from() + step : -1;
    half = type_of(u.moved) == pawn || u.captured ? 0 : half + 1;
    full += side;
    side ^= 1;
    key ^= t.castle_keys[rights];
    if (const int file = ep_file(); file >= 0) key ^= t.ep_keys[file];
    history.push_back(key);
}
void Position::unmake(Move m, const Undo& u) {
    history.pop_back();
    side ^= 1;
    remove(m.to());
    put(m.from(), u.moved);
    if (u.captured) put(u.captured_square, u.captured);
    if (m.flag() == castle) {
        const bool right = m.to() > m.from();
        put(m.from() + (right ? 3 : -4), remove(m.from() + (right ? 1 : -1)));
    }
    rights = u.rights; ep = u.ep; half = u.half; full = u.full; key = u.key;
}
int Position::repetitions() const {
    int count = 0;
    for (int i = int(history.size()) - 1, end = i - half; i >= 0 && i >= end; i -= 2)
        count += history[std::size_t(i)] == key;
    return count;
}
bool Position::dead() const {
    if (of(0,pawn) | of(1,pawn) | of(0,rook) | of(1,rook) | of(0,queen) | of(1,queen)) return false;
    const Bits knights = of(0,knight) | of(1,knight), bishops = of(0,bishop) | of(1,bishop);
    if (std::popcount(knights | bishops) <= 1) return true;
    constexpr Bits dark = 0xaa55aa55aa55aa55ULL;
    return !knights && (!(bishops & dark) || !(bishops & ~dark));
}
std::uint64_t perft(Position& p, int depth) {
    if (depth <= 0) return 1;
    const auto moves = p.legal();
    if (depth == 1) return std::uint64_t(moves.size);
    std::uint64_t count = 0;
    for (Move m : moves) {
        Undo u; p.make(m,u); count += perft(p,depth-1); p.unmake(m,u);
    }
    return count;
}
} // namespace caissa
