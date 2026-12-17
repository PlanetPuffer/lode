#include "codec/value_codec.hpp"

#include <algorithm>
#include <bit>

namespace lode::codec {

namespace {

constexpr unsigned kLeadingBits = 5;
constexpr unsigned kLengthBits = 6;
constexpr unsigned kMaxLeading = (1U << kLeadingBits) - 1;  // 31

}  // namespace

void ValueEncoder::push(double value) {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    if (count_ == 0) {
        out_->write(bits, 64);
    } else {
        const std::uint64_t x = bits ^ prev_;
        if (x == 0) {
            out_->write_bit(false);
        } else {
            out_->write_bit(true);
            const unsigned leading =
                std::min(static_cast<unsigned>(std::countl_zero(x)), kMaxLeading);
            const auto trailing = static_cast<unsigned>(std::countr_zero(x));
            const unsigned length = 64 - leading - trailing;
            // Reuse needs every set bit of x inside the current window, and is
            // taken only when its window bits cost no more than a new window's
            // header and bits; otherwise one wide XOR (a NaN, say) would set
            // the price of every later value in the block.
            const bool fits = leading >= leading_ && trailing >= trailing_;
            if (fits && 64 - leading_ - trailing_ <= kLeadingBits + kLengthBits + length) {
                out_->write_bit(false);
                out_->write(x >> trailing_, 64 - leading_ - trailing_);
            } else {
                out_->write_bit(true);
                out_->write(leading, kLeadingBits);
                // Length is 1..64; 64 does not fit in 6 bits and is stored as 0.
                out_->write(length == 64 ? 0 : length, kLengthBits);
                out_->write(x >> trailing, length);
                leading_ = leading;
                trailing_ = trailing;
            }
        }
    }
    prev_ = bits;
    ++count_;
}

Result<double> ValueDecoder::next() {
    if (done()) {
        return Status::error(Code::kInvalidArgument, "read past the last value in the block");
    }
    if (decoded_ == 0) {
        prev_ = in_->read(64);
    } else if (in_->read_bit()) {
        if (in_->read_bit()) {
            const auto leading = static_cast<unsigned>(in_->read(kLeadingBits));
            auto length = static_cast<unsigned>(in_->read(kLengthBits));
            if (length == 0) {
                length = 64;
            }
            if (leading + length > 64) {
                return Status::error(Code::kCorruption, "value window extends past 64 bits");
            }
            leading_ = leading;
            trailing_ = 64 - leading - length;
        } else if (leading_ == kNoWindow) {
            return Status::error(Code::kCorruption,
                                 "value stream reuses a window before defining one");
        }
        prev_ ^= in_->read(64 - leading_ - trailing_) << trailing_;
    }
    if (in_->overrun()) {
        return Status::error(Code::kCorruption, "value stream truncated");
    }
    ++decoded_;
    return std::bit_cast<double>(prev_);
}

}  // namespace lode::codec
