#include "caissa/nnue.hpp"
#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace caissa {
namespace {
int relative(int sq,int color) { return color ? sq ^ 56 : sq; }
int king_bucket(int sq,int color) {
    sq = relative(sq,color);
    return 2 * (sq / 16) + (sq % 8 >= 4 ? 1 : 0);
}
template<class T> void read_int(std::istream& stream, T& target, long long bound) {
    long long value = 0;
    if (!(stream >> value) || value < -bound || value > bound)
        throw std::invalid_argument("Invalid NNUE payload");
    target = static_cast<T>(value);
}
}
Network::Network(const std::filesystem::path& path) : weights_(nn_features) {
    std::ifstream input(path);
    std::string magic;
    int version{}, width{}, count{};
    if (!(input >> magic >> version >> width >> count) || magic != "CAISSA-NNUE" ||
        version != 1 || width != nn_width || count != nn_features)
        throw std::invalid_argument("Unsupported CAISSA network format");
    for (auto& b : bias_) read_int(input,b,32767);
    for (auto& row : weights_) for (auto& w : row) read_int(input,w,32767);
    for (auto& w : output_) read_int(input,w,32767);
    read_int(input,output_bias_,2000000000);
    if (input >> magic) throw std::invalid_argument("Unexpected trailing NNUE data");
}
void Network::update(std::array<std::int32_t,nn_width>& sum, int c, int ks, int p, int sq, int sign) const {
    const int t = type_of(p);
    if (!t || t == king) return;
    const int group = (color_of(p) == c ? 0 : 5) + t - 1;
    const auto& row = weights_[(king_bucket(ks,c) * 10 + group) * 64 + relative(sq,c)];
    for (int i = 0; i < nn_width; ++i) sum[i] += sign * row[i];
}
void Network::reset(std::array<std::int32_t,nn_width>& sum, const Position& p, int c) const {
    const int ks = p.king_square(c);
    for (int i = 0; i < nn_width; ++i) sum[i] = bias_[i];
    for (int sq = 0; sq < 64; ++sq) update(sum,c,ks,p.board[sq],sq,1);
}
Accumulator Network::refresh(const Position& p) const {
    Accumulator result;
    for (int c = 0; c < 2; ++c) reset(result.sum[c],p,c);
    return result;
}
Accumulator Network::advance(const Position& p, Move m, const Undo& u, const Accumulator& parent) const {
    Accumulator result = parent;
    const int mover = p.side ^ 1;
    for (int c = 0; c < 2; ++c) {
        const int ks = p.king_square(c);
        auto& sum = result.sum[c];
        if (c == mover && type_of(u.moved) == king && king_bucket(ks,c) != king_bucket(m.from(),c)) {
            reset(sum,p,c);
            continue;
        }
        update(sum,c,ks,u.moved,m.from(),-1);
        update(sum,c,ks,u.captured,u.captured_square,-1);
        update(sum,c,ks,p.board[m.to()],m.to(),1);
        if (m.flag() == castle) {
            const bool right = m.to() > m.from();
            update(sum,c,ks,piece(mover,rook),m.from()+(right ? 3 : -4),-1);
            update(sum,c,ks,piece(mover,rook),m.from()+(right ? 1 : -1),1);
        }
    }
    return result;
}
int Network::evaluate(const Accumulator& a, int side) const {
    std::int64_t raw = output_bias_;
    for (int i = 0; i < 2 * nn_width; ++i)
        raw += std::int64_t(std::clamp(a.sum[side ^ (i / nn_width)][i % nn_width],0,64)) * output_[i];
    return int(std::clamp(raw * 600 / 8192, std::int64_t(-20000), std::int64_t(20000)));
}
} // namespace caissa
