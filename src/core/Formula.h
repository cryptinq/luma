#pragma once
#include <array>
#include <string>
#include <vector>

namespace houle
{
// A mathematical expression, compiled into a list of operations for a small stack machine. No loop and
// no jump: its time is bounded by its length. Not for the audio thread.
class Formula
{
public:
    enum Variable { X, W, Y, Z, Q, In, Sel, Rand, numVariables };
    using Values = std::array<double, numVariables>;
    static constexpr int longest = 2000;         // characters

    explicit Formula (const std::string& text);
    bool ok() const { return error.empty(); }
    double eval (const Values&) const noexcept;  // never a NaN nor an infinity
    size_t length() const { return ops.size(); }  // its cost, for one value
    bool uses (Variable v) const { return used & (1u << v); }
    bool wholeTable() const { return uses (Y) || uses (Z) || assigned; } // one result for each image

    std::string error;                           // empty when it can be computed
    int at = 0;                                  // the character concerned

private:
    struct Op { int code; double value; int count; };
    struct Parser;
    std::vector<Op> ops;
    unsigned used = 0;
    bool assigned = false;                       // "z = ...": for all the images
};
}
