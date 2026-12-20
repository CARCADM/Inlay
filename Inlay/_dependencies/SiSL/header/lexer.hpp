#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace sisl {

enum class TokenKind {
    Identifier, Keyword, Number, Symbol, End
};

/// Owned spelling and one-based source coordinates (columns count bytes).
struct Token {
    TokenKind kind;
    std::string text;
    std::size_t line;
    std::size_t column;
};

/// Returns tokens including an end marker. Throws std::runtime_error on invalid input.
std::vector<Token> tokenize(std::string_view source);

/// Throws std::runtime_error with the offending token's line and column.
[[noreturn]] void syntaxError(const Token& token, const std::string& message);

} // namespace sisl
