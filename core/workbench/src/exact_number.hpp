#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Exact arithmetic on natural numbers of any size, for the property panel's conversions between frames and flicks.
namespace rmlui_visual::exact {

// A natural number of any size as 32-bit limbs, least significant first and without leading zero limbs, so the
// conversions between frames and flicks are exact for every int64 time and rate.
using Natural = std::vector<std::uint32_t>;

inline void trim(Natural& number) {
    while (!number.empty() && number.back() == 0) number.pop_back();
}

inline Natural natural(std::uint64_t value) {
    Natural number;
    for (; value; value >>= 32) number.push_back(static_cast<std::uint32_t>(value));
    return number;
}

inline void multiply_add(Natural& number, std::uint32_t factor, std::uint32_t addend) {
    std::uint64_t carry = addend;
    for (auto& limb : number) {
        const auto value = std::uint64_t(limb) * factor + carry;
        limb = static_cast<std::uint32_t>(value);
        carry = value >> 32;
    }
    if (carry) number.push_back(static_cast<std::uint32_t>(carry));
    trim(number);
}

inline Natural product(const Natural& left, const Natural& right) {
    if (left.empty() || right.empty()) return {};
    Natural out(left.size() + right.size(), 0);
    for (std::size_t i = 0; i < left.size(); ++i) {
        std::uint64_t carry = 0;
        for (std::size_t j = 0; j < right.size(); ++j) {
            const auto value = std::uint64_t(left[i]) * right[j] + out[i + j] + carry;
            out[i + j] = static_cast<std::uint32_t>(value);
            carry = value >> 32;
        }
        out[i + right.size()] = static_cast<std::uint32_t>(carry);
    }
    trim(out);
    return out;
}

inline Natural power_of_ten(std::size_t exponent) {
    auto number = natural(1);
    for (; exponent >= 9; exponent -= 9) multiply_add(number, 1'000'000'000, 0);
    for (; exponent > 0; --exponent) multiply_add(number, 10, 0);
    return number;
}

inline int compare(const Natural& left, const Natural& right) {
    if (left.size() != right.size()) return left.size() < right.size() ? -1 : 1;
    for (auto i = left.size(); i-- > 0;)
        if (left[i] != right[i]) return left[i] < right[i] ? -1 : 1;
    return 0;
}

inline void add(Natural& left, const Natural& right) {
    std::uint64_t carry = 0;
    for (std::size_t i = 0; i < right.size() || carry; ++i) {
        if (i == left.size()) left.push_back(0);
        const auto value = std::uint64_t(left[i]) + (i < right.size() ? right[i] : 0) + carry;
        left[i] = static_cast<std::uint32_t>(value);
        carry = value >> 32;
    }
}

// left -= right, where left >= right.
inline void subtract(Natural& left, const Natural& right) {
    std::int64_t borrow = 0;
    for (std::size_t i = 0; i < left.size(); ++i) {
        const auto value = std::int64_t(left[i]) - borrow - (i < right.size() ? std::int64_t(right[i]) : 0);
        borrow = value < 0 ? 1 : 0;
        left[i] = static_cast<std::uint32_t>(value + (borrow << 32));
    }
    trim(left);
}

inline std::size_t bit_length(const Natural& number) {
    if (number.empty()) return 0;
    std::size_t bits = 32 * (number.size() - 1);
    for (auto top = number.back(); top; top >>= 1) ++bits;
    return bits;
}

inline Natural shifted(const Natural& number, std::size_t bits) {
    if (number.empty()) return {};
    Natural out(bits / 32, 0);
    const auto offset = bits % 32;
    std::uint32_t carry = 0;
    for (const auto limb : number) {
        out.push_back(offset ? (limb << offset) | carry : limb);
        carry = offset ? limb >> (32 - offset) : 0;
    }
    if (carry) out.push_back(carry);
    return out;
}

// floor(dividend / divisor), and in inexact whether it left a remainder. It costs a subtraction per bit of the
// quotient. The divisor is not zero.
inline Natural floor_quotient(Natural remainder, const Natural& divisor, bool& inexact) {
    Natural quotient;
    const auto top = bit_length(remainder), bottom = bit_length(divisor);
    for (auto bit = top >= bottom ? top - bottom + 1 : 0; bit-- > 0;) {
        const auto step = shifted(divisor, bit);
        if (compare(remainder, step) < 0) continue;
        subtract(remainder, step);
        if (quotient.size() <= bit / 32) quotient.resize(bit / 32 + 1, 0);
        quotient[bit / 32] |= std::uint32_t(1) << (bit % 32);
    }
    trim(quotient);
    inexact = !remainder.empty();
    return quotient;
}

// The quotient rounded to the nearest natural number, a half up: floor((2 * dividend + divisor) / (2 * divisor)).
inline Natural rounded_quotient(const Natural& dividend, const Natural& divisor) {
    auto doubled = shifted(dividend, 1);
    add(doubled, divisor);
    bool inexact = false;
    return floor_quotient(std::move(doubled), shifted(divisor, 1), inexact);
}

inline std::string decimal(Natural number) {
    std::string text;
    while (!number.empty()) {
        std::uint64_t remainder = 0;
        for (auto i = number.size(); i-- > 0;) {
            const auto value = (remainder << 32) | number[i];
            number[i] = static_cast<std::uint32_t>(value / 1'000'000'000);
            remainder = value % 1'000'000'000;
        }
        trim(number);
        for (int digit = 0; digit < 9 && (!number.empty() || remainder); ++digit, remainder /= 10)
            text.insert(text.begin(), static_cast<char>('0' + remainder % 10));
    }
    return text.empty() ? "0" : text;
}

}
