#include "caissa/chess.hpp"
#include <cstdlib>
#include <optional>
#include <stdexcept>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* bytes, std::size_t count) {
    if (!count || count > 120) return 0;
    std::optional<caissa::Position> p;
    try { p.emplace(std::string_view(reinterpret_cast<const char*>(bytes), count)); }
    catch (const std::invalid_argument&) { return 0; }
    const auto old = p->fen();
    const auto hash = p->key;
    for (auto move : p->legal()) {
        caissa::Undo u;
        p->make(move,u);
        if (p->key != p->recompute_key()) std::abort();
        p->unmake(move,u);
        if (p->key != hash || p->fen() != old) std::abort();
    }
    return 0;
}
