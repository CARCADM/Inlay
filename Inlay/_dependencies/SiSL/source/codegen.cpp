#include "codegen.hpp"

#include "lexer.hpp"
#include "parser.hpp"
#include "private/checkedStage.hpp"
#include "private/types.hpp"
#include "semantic.hpp"
#include "sisl.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace sisl {
namespace {

using detail::isMatrix;
using detail::Type;
using detail::width;
using Kind = StatementKind;

struct Field {
    Type type;
    std::string name;
    unsigned extent = 0;
};

using Fields = std::vector<Field>;

int slots(Type type)
{
    return isMatrix(type) ? width(type) : 1;
}

// Separate storage classes and escape underscores, including GLSL's reserved "__".
std::string identifier(std::string prefix, const Token& token)
{
    for (char c : token.text) {
        if (c == '_') {
            prefix += "_u";
        } else {
            prefix += c;
        }
    }
    if (prefix.size() > 1024) {
        syntaxError(token, "generated identifier exceeds 1024 characters");
    }
    return prefix;
}

float numericValue(const Token& token)
{
    const auto& text = token.text;
    float value = 0.0f;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        syntaxError(token, "numeric literal outside the supported float range");
    }
    return value;
}

std::string number(const Token& token)
{
    // Keep integer-looking operands out of integer arithmetic.
    char buffer[64];
    const auto converted =
        std::to_chars(buffer, buffer + sizeof(buffer), numericValue(token), std::chars_format::general);
    std::string literal(buffer, converted.ptr);
    if (literal.find_first_of(".eE") == std::string::npos) {
        literal += ".0";
    }
    return literal;
}

// Recognize explicit zero values without trying to evaluate arbitrary shader math.
bool isLiteralZero(const Expression& node)
{
    if (node.kind == ExpressionKind::Number) {
        const auto& text = node.token.text;
        if (text.back() == 'i' || text.back() == 'u') return std::stoul(text) == 0;
        return numericValue(node.token) == 0.0f;
    }
    if (node.kind == ExpressionKind::Unary) {
        return isLiteralZero(node.children.front());
    }
    if (node.kind == ExpressionKind::Call && detail::isTypeName(node.token.text)) {
        return std::all_of(node.children.begin(), node.children.end(), isLiteralZero);
    }
    return false;
}

std::string swizzle(std::string text)
{
    constexpr std::string_view sets = "xyzwrgbastpq";
    for (auto& c : text) {
        c = sets[sets.find(c) % 4];
    }
    return text;
}

std::string hlslType(const Type& type)
{
    if (isMatrix(type)) {
        const auto n = std::to_string(width(type));
        return "float" + n + "x" + n;
    }
    return detail::isVector(type) ? detail::scalar(type) + std::to_string(width(type)) : type;
}

std::string extent(unsigned size)
{
    return size ? "[" + std::to_string(size) + "]" : "";
}

std::string blockName(const std::string& variable)
{
    return "Block" + variable;
}

bool integral(const Type& type)
{
    return detail::isInteger(detail::scalar(type));
}

Fields varyings(const Shader& stage)
{
    const auto kind = stage.stage == Stage::Vertex ? Kind::Output : Kind::Input;
    Fields fields;
    for (const auto& item : stage.statements) {
        if (item.kind == kind && item.name.text != "clipPosition") {
            fields.push_back({item.type->text, identifier("sislV", item.name)});
        }
    }
    std::sort(fields.begin(), fields.end(),
              [](const Field& a, const Field& b) { return a.name < b.name; });
    return fields;
}

class Generator {
public:
    Generator(const Shader& shader, Target target, const detail::Analysis& analysis)
        : shader_(shader), target_(target), hlsl_(target == Target::Hlsl),
          vertex_(shader.stage == Stage::Vertex), analysis_(analysis)
    {
        if (target != Target::Glsl && target != Target::Glsl430 && target != Target::Hlsl)
            throw std::invalid_argument("unknown shader target");
    }

    StageSource emit(const Shader* vertex)
    {
        collectFields();
        const auto links = varyings(vertex && hlsl_ ? *vertex : shader_);
        // Expressions determine the GLSL texture pairs and HLSL diagonal helpers.
        std::ostringstream body;
        for (const auto& item : shader_.statements) {
            if (item.kind == Kind::Function) function(item);
        }
        statements(body, shader_.statements, 1);

        std::ostringstream source;
        if (hlsl_) {
            hlslHeader(source, links);
            source << body.str() << (depth_ ? "" : "    return result;\n") << "}\n";
        } else {
            glslHeader(source, links);
            source << body.str() << "}\n";
        }
        if (!hlsl_) {
            for (unsigned i = 0; i < pairs_.size(); ++i) {
                bindings_.push_back({BindingKind::CombinedSampler, pairs_[i].first,
                                     "sislPair" + std::to_string(i), i, pairs_[i].second, 0,
                                     textureTypes_.at(pairs_[i].first)});
            }
        }
        return {source.str(), std::move(bindings_)};
    }

private:
    void collectFields()
    {
        std::set<unsigned> occupied;
        for (const auto& item : shader_.statements) {
            if (item.kind == Kind::Record) records_[item.name.text] = &item;
            if (item.kind == Kind::Storage) occupied.insert(item.binding);
            if (item.kind == Kind::Depth) depth_ = true;
            if (item.kind == Kind::Function) functions_.insert(item.name.text);
        }
        unsigned textureSlot = 0;
        bool position = false;
        int inputSlots = 0;
        for (const auto& item : shader_.statements) {
            const auto& name = item.name;
            if (item.kind == Kind::Storage) {
                const auto symbol = identifier("sislB", name);
                names_[name.text] = symbol;
                storage_.push_back(&item);
                Binding binding{BindingKind::Storage, name.text, symbol, item.binding, {}};
                if (!hlsl_) binding.blockName = blockName(symbol);
                const auto& type = item.type->text;
                if (records_.count(type)) {
                    for (const auto& field : records_.at(type)->body) {
                        binding.storageFields.push_back({field.name.text, field.type->text});
                        binding.stride += isMatrix(field.type->text) ? 64 : 16;
                    }
                } else {
                    binding.stride = isMatrix(type) ? 64 : 16;
                }
                bindings_.push_back(std::move(binding));
                continue;
            }
            if (item.kind != Kind::Uniform && item.kind != Kind::Input && item.kind != Kind::Output)
                continue;
            auto& symbol = names_[name.text];
            const auto type = item.type->text;
            if (item.kind == Kind::Uniform) {
                symbol = identifier("sislU", name);
                if (detail::isResource(type) && type != "sampler") {
                    while (occupied.count(textureSlot))
                        ++textureSlot;
                    if (hlsl_ && textureSlot >= 128) {
                        syntaxError(name, "HLSL supports up to 128 texture slots");
                    }
                    if (hlsl_) {
                        bindings_.push_back(
                            {BindingKind::Texture, name.text, symbol, textureSlot, {}, 0, type});
                    }
                    textures_.push_back({type, symbol, textureSlot++});
                    textureTypes_[name.text] = type;
                } else if (type == "sampler") {
                    if (hlsl_ && samplers_.size() >= 16) {
                        syntaxError(name, "HLSL supports up to 16 sampler slots");
                    }
                    if (hlsl_) {
                        bindings_.push_back({BindingKind::Sampler,
                                             name.text,
                                             symbol,
                                             static_cast<unsigned>(samplers_.size()),
                                             {}});
                    }
                    samplers_.push_back(symbol);
                } else {
                    uniforms_.push_back({type, symbol, item.extent});
                    bindings_.push_back({BindingKind::Uniform, name.text, symbol, 0, {}});
                    bindings_.back().extent = item.extent;
                }
                continue;
            }

            const bool input = item.kind == Kind::Input;
            std::string field;
            if (vertex_ && input) {
                inputSlots += slots(type);
                if (inputSlots > (hlsl_ ? 32 : 16)) {
                    syntaxError(name, "vertex inputs exceed the target's attribute slot budget");
                }
                field = identifier("sislA", name);
                bindings_.push_back({BindingKind::Attribute,
                                     name.text,
                                     field,
                                     static_cast<unsigned>(inputSlots - slots(type)),
                                     {}});
                attributes_.push_back({type, field});
            } else if (!vertex_ && !input) {
                if (isMatrix(type) || colors_.size() >= 8) {
                    syntaxError(name, "fragment shaders support up to 8 scalar or vector outputs");
                }
                field = identifier("sislC", name);
                bindings_.push_back(
                    {BindingKind::Color, name.text, field, static_cast<unsigned>(colors_.size()), {}});
                colors_.push_back({type, field});
            } else if (name.text == "clipPosition") {
                if (!vertex_) {
                    syntaxError(name, "clipPosition is reserved for rasterization; use another varying");
                }
                if (type != "vec4") {
                    syntaxError(name, "vertex output clipPosition must be vec4");
                }
                position = true;
                field = hlsl_ ? "sislPosition" : "gl_Position";
            } else {
                field = identifier("sislV", name);
            }
            symbol = hlsl_ ? (input ? "source." : "result.") + field : field;
        }
        if (vertex_ && !position) {
            syntaxError(shader_.entry, "vertex generation requires 'out vec4 clipPosition;'");
        }
    }

    void glslHeader(std::ostream& out, const Fields& links) const
    {
        out << (target_ == Target::Glsl430 ? "#version 430 core\n\n" : "#version 450 core\n\n");
        resources(out);
        int location = 0;
        for (const auto& field : attributes_) {
            out << "layout(location = " << location << ") in " << spelling(field.type) << ' '
                << field.name << extent(field.extent) << ";\n";
            location += slots(field.type);
        }
        for (const auto& field : links) {
            out << (integral(field.type) ? "flat " : "") << (vertex_ ? "out " : "in ")
                << spelling(field.type) << ' ' << field.name << extent(field.extent) << ";\n";
        }
        location = 0;
        for (const auto& field : colors_) {
            out << "layout(location = " << location++ << ") out " << spelling(field.type) << ' '
                << field.name << extent(field.extent) << ";\n";
        }
        for (const auto& field : uniforms_) {
            out << "uniform " << spelling(field.type) << ' ' << field.name << extent(field.extent)
                << ";\n";
        }
        for (std::size_t i = 0; i < pairs_.size(); ++i) {
            const auto& [texture, sampler] = pairs_[i];
            const auto& type = textureTypes_.at(texture);
            out << "layout(binding = " << i << ") uniform sampler" << type.substr(7) << " sislPair" << i
                << "; // " << texture << " + " << sampler << "\n";
        }
        out << helpers_.str() << "\nvoid main()\n{\n";
    }

    void hlslFields(std::ostream& out, const Fields& fields, const char* semantic) const
    {
        int index = 0;
        for (const auto& field : fields) {
            out << "    "
                << (integral(field.type) && std::string(semantic) == "TEXCOORD" ? "nointerpolation " : "")
                << spelling(field.type) << ' ' << field.name << " : " << semantic << index << ";\n";
            index += slots(field.type);
        }
    }

    void hlslHeader(std::ostream& out, const Fields& links) const
    {
        resources(out);
        for (const auto& texture : textures_) {
            out << "Texture" << texture.type.substr(7) << "<float4> " << texture.name << " : register(t"
                << texture.slot << ");\n";
        }
        for (std::size_t i = 0; i < samplers_.size(); ++i) {
            out << "SamplerState " << samplers_[i] << " : register(s" << i << ");\n";
        }
        if (!textures_.empty() || !samplers_.empty()) {
            out << '\n';
        }
        if (!uniforms_.empty()) {
            out << "cbuffer SislUniforms : register(b0)\n{\n";
            for (const auto& field : uniforms_) {
                out << "    " << (isMatrix(field.type) ? "column_major " : "") << spelling(field.type)
                    << ' ' << field.name << extent(field.extent) << ";\n";
            }
            out << "};\n\n";
        }

        // A shared struct preserves register packing even with reordered or unused inputs.
        out << "struct SislVaryings\n{\n    float4 sislPosition : SV_Position;\n";
        hlslFields(out, links, "TEXCOORD");
        out << "};\n\n";
        if (!attributes_.empty()) {
            out << "struct SislAttributes\n{\n";
            hlslFields(out, attributes_, "TEXCOORD");
            out << "};\n\n";
        }
        if (!colors_.empty()) {
            out << "struct SislColors\n{\n";
            hlslFields(out, colors_, "SV_Target");
            out << "};\n\n";
        }
        for (auto type : diagonals_) {
            const auto matrix = hlslType(type);
            out << matrix << " sislDiagonal" << width(type) << "(float value)\n{\n"
                << "    return " << matrix << '(';
            for (int i = 0; i < width(type) * width(type); ++i) {
                if (i != 0) {
                    out << ", ";
                }
                out << (i % (width(type) + 1) == 0 ? "value" : "0.0");
            }
            out << ");\n}\n\n";
        }

        for (const auto& name : sizes_) {
            const bool array = textureTypes_.at(name) == "texture2DArray";
            const auto n = array ? "3" : "2";
            out << "int" << n << " sislSize" << names_.at(name) << "(int mip) {\n"
                << "    uint w, h, layers, levels;\n    " << names_.at(name)
                << ".GetDimensions(mip, w, h, " << (array ? "layers, " : "") << "levels);\n"
                << "    return int" << n << "(w, h" << (array ? ", layers" : "") << ");\n}\n";
        }
        if (facing_) out << "static bool sislFront;\n";
        out << helpers_.str();
        const auto result = vertex_ ? "SislVaryings" : depth_ ? "void" : "SislColors";
        out << result << " main(";
        if (!vertex_) {
            out << "SislVaryings source";
            if (facing_) out << ", bool face : SV_IsFrontFace";
        } else if (!attributes_.empty()) {
            out << "SislAttributes source";
        }
        out << ")\n{\n";
        if (!depth_) out << "    " << result << " result;\n";
        if (facing_) out << "    sislFront = face;\n";
    }

    std::string spelling(const Type& type) const
    {
        if (records_.count(type)) return identifier("sislT", records_.at(type)->name);
        return hlsl_ ? hlslType(type) : type;
    }

    void resources(std::ostream& out) const
    {
        for (const auto& item : shader_.statements) {
            if (item.kind != Kind::Record) continue;
            const auto type = spelling(item.name.text);
            out << "struct " << type << " {\n";
            for (const auto& field : item.body) {
                out << "    " << spelling(field.type->text) << ' ' << identifier("sislM", field.name)
                    << ";\n";
            }
            out << "};\n";
            if (!hlsl_) continue;
            // HLSL has aggregate initialization, but no GLSL-style structure constructors.
            out << type << " make" << type << "(";
            for (const auto& field : item.body) {
                if (&field != &item.body.front()) out << ", ";
                out << spelling(field.type->text) << ' ' << identifier("sislM", field.name);
            }
            out << ") {\n    " << type << " value;\n";
            for (const auto& field : item.body) {
                const auto member = identifier("sislM", field.name);
                out << "    value." << member << " = " << member << ";\n";
            }
            out << "    return value;\n}\n";
        }
        for (const auto* item : storage_) {
            const auto& name = names_.at(item->name.text);
            const auto type = spelling(item->type->text);
            if (hlsl_) {
                out << "StructuredBuffer<" << type << "> " << name << " : register(t" << item->binding
                    << ");\n";
            } else {
                out << "layout(std430, binding = " << item->binding << ") readonly buffer " << blockName(name)
                    << " { " << type << " " << name << "[]; };\n";
            }
        }
    }

    void function(const Statement& item)
    {
        helpers_ << spelling(item.type->text) << ' ' << identifier("sislF", item.name) << '(';
        for (const auto& param : item.parameters) {
            if (&param != &item.parameters.front()) helpers_ << ", ";
            if (!param.op.empty()) helpers_ << "inout ";
            helpers_ << spelling(param.type->text) << ' ' << identifier("sislL", param.name);
        }
        helpers_ << ") {\n";
        statements(helpers_, item.body, 1);
        helpers_ << "}\n";
    }

    std::string simple(const Statement& item)
    {
        if (item.kind == Kind::Local) {
            const auto& initial = item.extent ? item.elements.front() : *item.value;
            const auto type = spelling(analysis_.types.at(&initial));
            auto text = type + " " + identifier("sislL", item.name) + extent(item.extent) + " = ";
            if (!item.extent) return text + expression(initial);
            text += hlsl_ ? "{" : type + extent(item.extent) + "(";
            for (const auto& element : item.elements) {
                if (&element != &initial) text += ", ";
                text += expression(element);
            }
            return text + (hlsl_ ? "}" : ")");
        }
        if (item.kind == Kind::Assignment) {
            const auto lhs = expression(*item.target);
            if (!item.value) return lhs + item.op;
            if ((item.op == "/=" || item.op == "%=") && isLiteralZero(*item.value)) {
                syntaxError(item.name, "division by literal zero");
            }
            const auto rhs = expression(*item.value);
            if (hlsl_ && item.op == "*=" && isMatrix(analysis_.types.at(&*item.value))) {
                if (item.target->kind != ExpressionKind::Name) {
                    syntaxError(item.name, "HLSL matrix compound product requires a simple variable");
                }
                return lhs + " = mul(" + lhs + ", " + rhs + ")";
            }
            return lhs + " " + item.op + " " + rhs;
        }
        if (item.kind == Kind::Call) return expression(*item.value);
        if (item.kind == Kind::Return && item.value) return "return " + expression(*item.value);
        return item.name.text;
    }

    void statements(std::ostream& out, const std::vector<Statement>& body, unsigned depth)
    {
        const std::string indent(depth * 4, ' ');
        for (const auto& item : body) {
            switch (item.kind) {
                case Kind::Local:
                case Kind::Assignment:
                case Kind::Return:
                case Kind::Call:
                case Kind::Continue:
                case Kind::Break:
                case Kind::Discard:
                    out << indent << simple(item) << ";\n";
                    break;
                case Kind::If:
                case Kind::While:
                case Kind::For:
                    out << indent << item.name.text << " (";
                    if (item.kind == Kind::For) {
                        out << simple(item.parameters[0]) << "; " << expression(*item.value) << "; "
                            << simple(item.parameters[1]);
                    } else {
                        // Control-flow parentheses already group the outer comparison.
                        out << expression(*item.value, false);
                    }
                    out << ") {\n";
                    statements(out, item.body, depth + 1);
                    if (!item.alternative.empty()) {
                        out << indent << "} else {\n";
                        statements(out, item.alternative, depth + 1);
                    }
                    out << indent << "}\n";
                    break;
                default:
                    break;
            }
        }
    }

    std::string expression(const Expression& node, bool groupBinary = true)
    {
        const auto& text = node.token.text;
        const auto& args = node.children;
        switch (node.kind) {
            case ExpressionKind::Name:
                if (text == "true" || text == "false") return text;
                return analysis_.locals.count(&node) ? identifier("sislL", node.token) : names_.at(text);
            case ExpressionKind::Number:
                if (text.back() == 'i' || text.back() == 'u') {
                    return std::to_string(std::stoul(text)) + (text.back() == 'u' ? "u" : "");
                }
                return number(node.token);
            case ExpressionKind::Unary:
                return "(" + text + expression(args[0]) + ")";
            case ExpressionKind::Member: {
                const auto member = records_.count(analysis_.types.at(&args[0]))
                                        ? identifier("sislM", node.token)
                                        : swizzle(text);
                return "(" + expression(args[0]) + ")." + member;
            }
            case ExpressionKind::Index: {
                auto base = expression(args[0]);
                if (hlsl_ && analysis_.types.count(&args[0]) && isMatrix(analysis_.types.at(&args[0]))) {
                    base = "transpose(" + base + ")";
                }
                return base + "[" + expression(args[1]) + "]";
            }
            case ExpressionKind::Conditional: {
                const auto test = expression(args[0]);
                const auto yes = expression(args[1]);
                return "(" + test + " ? " + yes + " : " + expression(args[2]) + ")";
            }
            case ExpressionKind::Binary: {
                const auto left = expression(args[0]);
                const auto right = expression(args[1]);
                if ((text == "/" || text == "%") && isLiteralZero(args[1])) {
                    syntaxError(node.token, "division by literal zero");
                }
                const auto& a = analysis_.types.at(&args[0]);
                const auto& b = analysis_.types.at(&args[1]);
                if (hlsl_ && text == "*" && (isMatrix(a) || isMatrix(b)) && a != "float" &&
                    b != "float") {
                    return "mul(" + left + ", " + right + ")";
                }
                const auto binary = left + " " + text + " " + right;
                return groupBinary ? "(" + binary + ")" : binary;
            }
            case ExpressionKind::Call:
                return call(node);
        }
        throw std::logic_error("unknown expression");
    }

    std::string sample(const Expression& node)
    {
        const auto& name = node.token.text;
        const auto& texture = node.children[0].token.text;
        const auto& sampler = node.children[1].token.text;
        if (hlsl_) {
            const auto& image = names_.at(texture);
            const auto coord = expression(node.children[2]);
            if (name == "textureSize") {
                sizes_.insert(texture);
                return "sislSize" + image + "(" + coord + ")";
            }
            if (name == "texelFetch") {
                const auto vector = textureTypes_.at(texture) == "texture2D" ? "int3" : "int4";
                return image + ".Load(" + vector + "(" + coord + ", " + expression(node.children[3]) +
                       "))";
            }
            return image + ".Sample(" + names_.at(sampler) + ", " + coord + ")";
        }
        const auto pair = std::make_pair(texture, sampler);
        const auto existing = std::find(pairs_.begin(), pairs_.end(), pair);
        const auto unit = existing - pairs_.begin();
        if (existing == pairs_.end()) pairs_.push_back(pair);
        std::string result = (name == "sample" ? "texture" : name) + "(sislPair" + std::to_string(unit) +
                             ", " + expression(node.children[2]);
        if (name == "texelFetch") result += ", " + expression(node.children[3]);
        return result + ")";
    }

    std::string call(const Expression& node)
    {
        const auto& name = node.token.text;
        if (name == "sample" || name == "textureSize" || name == "texelFetch") return sample(node);
        if (name == "frontFacing") {
            facing_ = true;
            return hlsl_ ? "sislFront" : "gl_FrontFacing";
        }
        const auto& type = analysis_.types.at(&node);
        if (name == "normalize" && isLiteralZero(node.children.front())) {
            syntaxError(node.token, "cannot normalize a literal zero vector");
        }
        static const std::map<std::string, std::string> comparisons{
            {"greaterThan", ">"},    {"lessThan", "<"}, {"greaterThanEqual", ">="},
            {"lessThanEqual", "<="}, {"equal", "=="},   {"notEqual", "!="}};
        if (hlsl_ && comparisons.count(name)) {
            const auto lhs = expression(node.children[0]);
            return "(" + lhs + " " + comparisons.at(name) + " " + expression(node.children[1]) + ")";
        }
        std::string args;
        for (const auto& child : node.children) {
            if (!args.empty()) args += ", ";
            args += expression(child);
        }
        if (records_.count(name)) return (hlsl_ ? "make" : "") + spelling(name) + "(" + args + ")";
        if (functions_.count(name)) return identifier("sislF", node.token) + "(" + args + ")";
        if (!hlsl_) return name + "(" + args + ")";
        if (!detail::isTypeName(name)) {
            static const std::map<std::string, std::string> aliases{
                {"mix", "lerp"}, {"dFdx", "ddx"}, {"dFdy", "ddy"}};
            auto result = (aliases.count(name) ? aliases.at(name) : name) + "(" + args + ")";
            if (name == "sign") result = "((" + spelling(type) + ")" + result + ")";
            return result;
        }

        if (node.children.size() == 1) {
            if (analysis_.types.at(&node.children.front()) == type) {
                return args;
            }
            if (isMatrix(type)) {
                diagonals_.insert(type);
                return "sislDiagonal" + std::to_string(width(type)) + "(" + args + ")";
            }
            return "((" + hlslType(type) + ")(" + args + "))";
        }
        // SiSL and GLSL consume columns, HLSL constructors consume rows.
        const auto value = hlslType(type) + "(" + args + ")";
        return isMatrix(type) ? "transpose(" + value + ")" : value;
    }

    const Shader& shader_;
    Target target_;
    std::vector<Binding> bindings_;
    bool hlsl_;
    bool vertex_;
    const detail::Analysis& analysis_;
    std::map<std::string, std::string> names_;
    Fields attributes_;
    Fields colors_;
    Fields uniforms_;
    struct Texture {
        Type type;
        std::string name;
        unsigned slot;
    };
    std::vector<Texture> textures_;
    std::map<std::string, Type> textureTypes_;
    std::map<Type, const Statement*> records_;
    std::vector<const Statement*> storage_;
    std::set<std::string> functions_;
    std::set<std::string> sizes_;
    std::ostringstream helpers_;
    bool facing_ = false;
    bool depth_ = false;
    std::vector<std::string> samplers_;
    std::vector<std::pair<std::string, std::string>> pairs_;
    std::set<Type> diagonals_;
};

} // namespace

StageSource detail::emitStage(const CheckedStage& stage, Target target, const Shader* vertex)
{
    return Generator(stage.shader, target, stage.analysis).emit(vertex);
}

StageSource generateStage(const Shader& shader, Target target, const Shader* vertex)
{
    const auto analysis = detail::analyze(shader);
    Generator generator(shader, target, analysis);
    if (vertex) {
        if (shader.stage != Stage::Fragment || vertex->stage != Stage::Vertex) {
            throw std::invalid_argument("only fragment generation accepts a vertex partner");
        }
        validate(*vertex);
        validateInterfaces(*vertex, "vertex", shader, "fragment");
    }
    return generator.emit(vertex);
}

std::string generate(const Shader& shader, Target target, const Shader* vertex)
{
    return generateStage(shader, target, vertex).source;
}

} // namespace sisl
