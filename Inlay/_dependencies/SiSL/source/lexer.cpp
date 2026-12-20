#include "lexer.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace sisl {
namespace {

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool startsName(char c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isKeyword(std::string_view word)
{
    return word == "vertex" || word == "fragment" || word == "in" ||
           word == "out" || word == "uniform" || word == "let" ||
           word == "if" || word == "else" || word == "while" || word == "for" ||
           word == "continue" || word == "break" || word == "discard" ||
           word == "struct" || word == "fn" || word == "inout" || word == "storage";
}

class Lexer {
public:
    explicit Lexer(std::string_view source) : source_(source) {}

    std::vector<Token> scan()
    {
        std::vector<Token> tokens;
        while (offset_ < source_.size()) {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                advance();
                continue;
            }

            const auto start = offset_;
            Token token{TokenKind::Symbol, "", line_, column_};
            if (c == '/' && peek(1) == '/') {
                while (offset_ < source_.size() && peek() != '\n' && peek() != '\r') {
                    advance();
                }
                continue;
            }
            if (c == '/' && peek(1) == '*') {
                advance();
                advance();
                while (peek() != '*' || peek(1) != '/') {
                    if (offset_ == source_.size()) {
                        syntaxError(token, "unterminated block comment");
                    }
                    advance();
                }
                advance();
                advance();
                continue;
            }

            if (startsName(c)) {
                while (startsName(peek()) || isDigit(peek())) {
                    advance();
                }
                const auto name = source_.substr(start, offset_ - start);
                token.kind = isKeyword(name) ? TokenKind::Keyword : TokenKind::Identifier;
            } else if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
                scanNumber(token);
                token.kind = TokenKind::Number;
            } else if (std::string_view("{}[]();,=+-*/.!<>&|?:%").find(c) != std::string_view::npos) {
                advance();
                if ((peek() == '=' && std::string_view("=!<>+-*/%").find(c) != std::string_view::npos)
                    || (peek() == c && std::string_view("&|+-").find(c) != std::string_view::npos)) {
                    advance();
                }
            } else {
                syntaxError(token, std::string("unexpected character '") + c + "'");
            }
            token.text = source_.substr(start, offset_ - start);
            tokens.push_back(token);
        }
        tokens.push_back({TokenKind::End, "", line_, column_});
        return tokens;
    }

private:
    char peek(std::size_t ahead = 0) const
    {
        return offset_ + ahead < source_.size() ? source_[offset_ + ahead] : '\0';
    }

    void advance()
    {
        const char c = source_[offset_++];
        if (c == '\r' && peek() == '\n') {
            ++offset_;
        }
        if (c == '\r' || c == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
    }

    void scanNumber(const Token& start)
    {
        while (isDigit(peek())) {
            advance();
        }
        if (peek() == '.') {
            advance();
            while (isDigit(peek())) {
                advance();
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            advance();
            if (peek() == '+' || peek() == '-') {
                advance();
            }
            if (!isDigit(peek())) {
                syntaxError(start, "expected digits in exponent");
            }
            while (isDigit(peek())) {
                advance();
            }
        }
        if (peek() == 'i' || peek() == 'u') {
            advance();
        }
        if (startsName(peek()) || (peek() == '.' && isDigit(peek(1)))) {
            syntaxError(start, "invalid numeric literal");
        }
    }

    std::string_view source_;
    std::size_t offset_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
};

} // namespace

std::vector<Token> tokenize(std::string_view source)
{
    if (source.substr(0, 3) == "\xEF\xBB\xBF") {
        source.remove_prefix(3);
    }
    return Lexer(source).scan();
}

void syntaxError(const Token& token, const std::string& message)
{
    throw std::runtime_error(std::to_string(token.line) + ":" +
                             std::to_string(token.column) + ": " + message);
}

} // namespace sisl
