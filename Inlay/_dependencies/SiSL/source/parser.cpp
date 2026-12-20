#include "parser.hpp"

#include "lexer.hpp"

#include <charconv>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sisl {
namespace {

int precedence(std::string_view op)
{
    if (op == "||") return 1;
    if (op == "&&") return 2;
    if (op == "==" || op == "!=") return 3;
    if (op == "<" || op == ">" || op == "<=" || op == ">=") return 4;
    if (op == "+" || op == "-") return 5;
    if (op == "*" || op == "/" || op == "%") return 6;
    return 0;
}

class Parser {
public:
    explicit Parser(std::string_view source) : tokens_(tokenize(source)) {}

    Shader parseShader()
    {
        Stage stage;
        if (match("vertex")) {
            stage = Stage::Vertex;
        } else if (match("fragment")) {
            stage = Stage::Fragment;
        } else {
            syntaxError(current(), "expected 'vertex' or 'fragment'");
        }

        Shader shader{stage, identifier("entry name"), {}};
        shader.statements = block(0);
        if (current().kind != TokenKind::End) {
            syntaxError(current(), "expected end of file after shader");
        }
        return shader;
    }

private:
    const Token& current() const
    {
        return tokens_[index_];
    }

    bool match(std::string_view text)
    {
        if (current().text != text) {
            return false;
        }
        ++index_;
        return true;
    }

    void expect(const std::string& text)
    {
        if (!match(text)) {
            syntaxError(current(), "expected '" + text + "'");
        }
    }

    Token identifier(const std::string& description)
    {
        if (current().kind != TokenKind::Identifier) {
            syntaxError(current(), "expected " + description);
        }
        return tokens_[index_++];
    }

    using Kind = StatementKind;

    unsigned integer(unsigned limit, unsigned minimum = 0)
    {
        const auto& token = current();
        const auto& text = token.text;
        unsigned result = 0;
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, result);
        if (parsed.ec != std::errc{} || parsed.ptr != end || result < minimum || result > limit) {
            syntaxError(token, "expected integer in range " + std::to_string(minimum) + ".." +
                                   std::to_string(limit));
        }
        ++index_;
        return result;
    }

    std::vector<Statement> block(int depth)
    {
        if (depth > 48) syntaxError(current(), "blocks nested too deeply");
        expect("{");
        std::vector<Statement> items;
        while (!match("}")) {
            if (current().kind == TokenKind::End) syntaxError(current(), "expected '}' to close shader");
            items.push_back(statement(depth));
        }
        return items;
    }

    Statement typed(Kind kind)
    {
        auto type = identifier("type name");
        Statement item{kind, identifier("variable name"), type};
        if (kind != Kind::Storage && match("[")) {
            item.extent = integer(4096, 1);
            expect("]");
        }
        return item;
    }

    Statement statement(int depth)
    {
        const auto first = current();
        if (match("struct")) {
            Statement record{Kind::Record, identifier("structure name")};
            expect("{");
            while (!match("}")) {
                record.body.push_back(typed(Kind::Field));
                expect(";");
            }
            match(";");
            return record;
        }
        if (match("fn")) {
            auto function = typed(Kind::Function);
            expect("(");
            if (!match(")")) {
                do {
                    const bool writable = match("inout");
                    auto parameter = typed(Kind::Parameter);
                    if (writable) parameter.op = "inout";
                    function.parameters.push_back(std::move(parameter));
                } while (match(","));
                expect(")");
            }
            function.body = block(depth + 1);
            return function;
        }
        if (match("if") || match("while") || match("for")) {
            Statement item{first.text == "if"    ? Kind::If
                           : first.text == "for" ? Kind::For
                                                 : Kind::While,
                           first};
            expect("(");
            if (item.kind == Kind::For) {
                expect("let");
                item.parameters.push_back(local());
                expect(";");
            }
            item.value = expression();
            if (item.kind == Kind::For) {
                expect(";");
                item.parameters.push_back(update());
            }
            expect(")");
            item.body = block(depth + 1);
            if (item.kind == Kind::If && match("else")) {
                if (current().text == "if") {
                    if (depth > 48) syntaxError(current(), "too many else branches");
                    item.alternative.push_back(statement(depth + 1));
                } else {
                    item.alternative = block(depth + 1);
                }
            }
            return item;
        }
        auto item = simple();
        expect(";");
        return item;
    }

    Statement simple()
    {
        const auto first = current();
        if (match("in")) return typed(Kind::Input);
        if (match("out")) return typed(Kind::Output);
        if (match("uniform")) return typed(Kind::Uniform);
        if (match("storage")) {
            expect("readonly");
            auto item = typed(Kind::Storage);
            expect("[");
            expect("]");
            expect("binding");
            expect("(");
            item.binding = integer(127);
            expect(")");
            return item;
        }
        if (match("let")) return local();
        if (match("break")) return {Kind::Break, first};
        if (match("continue")) return {Kind::Continue, first};
        if (match("discard")) return {Kind::Discard, first};
        // Contextual keywords preserve existing shader identifiers.
        if (first.text == "depth" && tokens_[index_ + 1].text == ";") {
            ++index_;
            return {Kind::Depth, first};
        }
        if (first.text == "return" && tokens_[index_ + 1].text != "=") {
            ++index_;
            Statement item{Kind::Return, first};
            if (current().text != ";") item.value = expression();
            return item;
        }
        return update();
    }

    Statement local()
    {
        auto name = identifier("local name");
        Statement item{Kind::Local, name};
        if (match("[")) {
            item.extent = integer(4096, 1);
            expect("]");
            expect("=");
            expect("{");
            do {
                item.elements.push_back(expression());
            } while (match(","));
            expect("}");
        } else {
            expect("=");
            item.value = expression();
        }
        return item;
    }

    Statement update()
    {
        const auto first = current();
        const bool prefix = match("++") || match("--");
        Statement item{Kind::Assignment, current()};
        item.target = primary(0);
        if (prefix && item.target->kind == ExpressionKind::Call) {
            syntaxError(first, "expected writable target");
        }
        if (prefix) {
            item.op = first.text;
        } else if (item.target->kind == ExpressionKind::Call) {
            item.kind = Kind::Call;
            item.value = std::move(item.target);
        } else {
            item.op = current().text;
            if (match("++") || match("--")) return item;
            if (!match("=") && !match("+=") && !match("-=") && !match("*=") && !match("/=") &&
                !match("%="))
                syntaxError(current(), "expected assignment");
            item.value = expression();
        }
        return item;
    }

    // Limit both recursive descent and the tree depth of long left-associative chains.
    Expression expression(int minimum = 1, int depth = 0)
    {
        checkDepth(depth);
        auto left = primary(depth);
        while (precedence(current().text) >= minimum) {
            checkDepth(++depth);
            auto op = tokens_[index_++];
            // Equal-precedence operators belong to the outer loop.
            auto right = expression(precedence(op.text) + 1, depth);
            Expression binary{ExpressionKind::Binary, op, {}};
            binary.children.push_back(std::move(left));
            binary.children.push_back(std::move(right));
            left = std::move(binary);
        }
        if (minimum == 1 && match("?")) {
            Expression choice{ExpressionKind::Conditional, tokens_[index_ - 1], {}};
            choice.children.push_back(std::move(left));
            choice.children.push_back(expression(1, depth + 1));
            expect(":");
            choice.children.push_back(expression(1, depth + 1));
            return choice;
        }
        return left;
    }

    Expression primary(int depth)
    {
        const auto& token = current();
        if (match("+") || match("-") || match("!")) {
            Expression unary{ExpressionKind::Unary, token, {}};
            unary.children.push_back(expression(7, depth + 1));
            return unary;
        }

        auto result = atom(depth);
        while (current().text == "." || current().text == "[") {
            if (match("[")) {
                checkDepth(++depth);
                Expression index{ExpressionKind::Index, tokens_[index_ - 1], {}};
                index.children.push_back(std::move(result));
                index.children.push_back(expression(1, depth));
                expect("]");
                result = std::move(index);
                continue;
            }
            expect(".");
            checkDepth(++depth);
            Expression member{ExpressionKind::Member, identifier("member name"), {}};
            member.children.push_back(std::move(result));
            result = std::move(member);
        }
        return result;
    }

    Expression atom(int depth)
    {
        if (match("(")) {
            auto inner = expression(1, depth + 1);
            expect(")");
            return inner;
        }
        if (current().kind == TokenKind::Number) {
            return {ExpressionKind::Number, tokens_[index_++], {}};
        }

        auto name = identifier("expression");
        if (!match("(")) {
            return {ExpressionKind::Name, name, {}};
        }
        Expression call{ExpressionKind::Call, name, {}};
        if (!match(")")) {
            do {
                call.children.push_back(expression(1, depth + 1));
            } while (match(","));
            expect(")");
        }
        return call;
    }

    void checkDepth(int depth) const
    {
        if (depth > 64) {
            syntaxError(current(), "expression too complex");
        }
    }

    std::vector<Token> tokens_;
    std::size_t index_ = 0;
};

} // namespace

Shader parse(std::string_view source)
{
    return Parser(source).parseShader();
}

} // namespace sisl
