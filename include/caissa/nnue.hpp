#pragma once
#include "caissa/chess.hpp"
#include <filesystem>

namespace caissa {
inline constexpr int nn_width = 24;
inline constexpr int nn_features = 8 * 10 * 64;
struct Accumulator {
    std::array<std::array<std::int32_t, nn_width>,2> sum{};
    bool operator==(const Accumulator&) const = default;
};
class Network {
public:
    explicit Network(const std::filesystem::path& path);
    Accumulator refresh(const Position& position) const;
    Accumulator advance(const Position& after, Move move, const Undo& undo,
                        const Accumulator& before) const;
    int evaluate(const Accumulator& accum, int side) const;
private:
    std::vector<std::array<std::int16_t, nn_width>> weights_;
    std::array<std::int16_t, nn_width> bias_{};
    std::array<std::int16_t, 2 * nn_width> output_{};
    std::int32_t output_bias_{};
    void update(std::array<std::int32_t,nn_width>&, int color, int king_square,
                int p, int square, int sign) const;
    void reset(std::array<std::int32_t,nn_width>&, const Position&, int color) const;
};
} // namespace caissa
