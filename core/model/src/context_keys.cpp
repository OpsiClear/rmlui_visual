#include <rmlui_visual/context_keys.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <regex>
#include <sstream>
#include <utility>

namespace rmlui_visual {

void ContextKeyService::set(std::string_view key, ContextValue value) {
    if (key.empty()) return;
    const auto it = values_.find(key);
    if (it == values_.end()) {
        values_.emplace(std::string(key), std::move(value));
    } else {
        if (it->second == value) return;
        it->second = std::move(value);
    }
    ++revision_;
}

void ContextKeyService::set_string(std::string_view key, std::string_view value) {
    if (key.empty()) return;
    const auto it = values_.find(key);
    if (it == values_.end()) {
        values_.emplace(std::string(key), std::string(value));
    } else if (auto* existing = std::get_if<std::string>(&it->second)) {
        if (*existing == value) return;
        *existing = value;
    } else {
        it->second = std::string(value);
    }
    ++revision_;
}

bool ContextKeyService::remove(std::string_view key) {
    const auto it = values_.find(key);
    if (it == values_.end()) return false;
    values_.erase(it);
    ++revision_;
    return true;
}

void ContextKeyService::clear() {
    if (values_.empty()) return;
    values_.clear();
    ++revision_;
}

const ContextValue* ContextKeyService::find(std::string_view key) const {
    if (const auto it = values_.find(key); it != values_.end()) return &it->second;
    return parent_ ? parent_->find(key) : nullptr;
}

std::optional<ContextValue> ContextKeyService::get(std::string_view key) const {
    if (const auto* value = find(key)) return *value;
    return std::nullopt;
}

std::map<std::string, ContextValue, std::less<>> ContextKeyService::flatten() const {
    auto result = parent_ ? parent_->flatten() : std::map<std::string, ContextValue, std::less<>>{};
    for (const auto& [key, value] : values_) result.insert_or_assign(key, value);
    return result;
}

namespace {

bool is_truthy(const ContextValue* value) {
    if (const auto* b = std::get_if<bool>(value)) return *b;
    if (const auto* d = std::get_if<double>(value)) return *d != 0.0 && !std::isnan(*d);
    if (const auto* s = std::get_if<std::string>(value)) return !s->empty();
    return false;
}

std::optional<double> numeric(const ContextValue* value) {
    if (const auto* d = std::get_if<double>(value)) return *d;
    if (const auto* b = std::get_if<bool>(value)) return *b ? 1.0 : 0.0;
    return std::nullopt;
}

bool values_equal(const ContextValue* actual, const ContextValue& expected) {
    if (!actual) {
        if (const auto* b = std::get_if<bool>(&expected)) return !*b;
        return false;
    }
    if (actual->index() == expected.index()) return *actual == expected;
    if (const auto* ab = std::get_if<bool>(actual)) {
        if (const auto* ed = std::get_if<double>(&expected)) return (*ab ? 1.0 : 0.0) == *ed;
        if (const auto* es = std::get_if<std::string>(&expected)) return (*ab ? "true" : "false") == *es;
    }
    if (const auto* ad = std::get_if<double>(actual)) {
        if (const auto* eb = std::get_if<bool>(&expected)) return *ad == (*eb ? 1.0 : 0.0);
    }
    if (const auto* as = std::get_if<std::string>(actual)) {
        if (const auto* eb = std::get_if<bool>(&expected)) return *as == (*eb ? "true" : "false");
    }
    return false;
}

}

bool ContextKeyService::truthy(std::string_view key) const {
    return is_truthy(find(key));
}

struct WhenClause::Node {
    enum class Kind { True, Or, And, Not, Key, Equals, NotEquals, Less, LessEqual, Greater, GreaterEqual, In, NotIn, Regex };
    Kind kind = Kind::True;
    std::shared_ptr<const Node> left;
    std::vector<std::shared_ptr<const Node>> children;
    std::string key;
    ContextValue value;
    std::vector<std::string> set_values;
    std::optional<std::regex> regex;

    bool eval(const ContextKeyService& ctx) const {
        switch (kind) {
        case Kind::True: return true;
        case Kind::Or: return std::any_of(children.begin(), children.end(), [&](const auto& c) { return c->eval(ctx); });
        case Kind::And: return std::all_of(children.begin(), children.end(), [&](const auto& c) { return c->eval(ctx); });
        case Kind::Not: return !left->eval(ctx);
        case Kind::Key: return ctx.truthy(key);
        case Kind::Equals: return values_equal(ctx.find(key), value);
        case Kind::NotEquals: return !values_equal(ctx.find(key), value);
        case Kind::Less:
        case Kind::LessEqual:
        case Kind::Greater:
        case Kind::GreaterEqual: {
            const auto actual = numeric(ctx.find(key));
            const auto expected = numeric(&value);
            if (!actual || !expected) return false;
            if (kind == Kind::Less) return *actual < *expected;
            if (kind == Kind::LessEqual) return *actual <= *expected;
            if (kind == Kind::Greater) return *actual > *expected;
            return *actual >= *expected;
        }
        case Kind::In:
        case Kind::NotIn: {
            const auto* s = std::get_if<std::string>(ctx.find(key));
            const bool member = s && std::find(set_values.begin(), set_values.end(), *s) != set_values.end();
            return kind == Kind::In ? member : !member;
        }
        case Kind::Regex: {
            const auto* s = std::get_if<std::string>(ctx.find(key));
            return s && regex && std::regex_search(*s, *regex);
        }
        }
        return false;
    }
};

namespace {

class Parser {
    static constexpr int max_depth_ = 64;
    std::string_view src_;
    std::size_t pos_ = 0;
    int depth_ = 0;

    struct DepthGuard {
        int& depth;
        explicit DepthGuard(int& d) : depth(d) { ++depth; }
        ~DepthGuard() { --depth; }
    };

    void skip_ws() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) ++pos_;
    }

    bool consume(std::string_view token) {
        skip_ws();
        if (src_.substr(pos_, token.size()) != token) return false;
        pos_ += token.size();
        return true;
    }

    static bool is_ident_char(unsigned char c) {
        return std::isalnum(c) || c == '_' || c == '.' || c == '-' || c == ':' || c == '/';
    }

    bool consume_word(std::string_view token) {
        skip_ws();
        const auto end = pos_ + token.size();
        if (src_.substr(pos_, token.size()) != token ||
            (end < src_.size() && is_ident_char(static_cast<unsigned char>(src_[end]))))
            return false;
        pos_ = end;
        return true;
    }

    std::optional<std::string> read_ident() {
        skip_ws();
        const std::size_t start = pos_;
        while (pos_ < src_.size() && is_ident_char(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        if (pos_ == start) return std::nullopt;
        return std::string(src_.substr(start, pos_ - start));
    }

    std::optional<std::string> read_quoted() {
        skip_ws();
        if (pos_ >= src_.size() || (src_[pos_] != '\'' && src_[pos_] != '"')) return std::nullopt;
        const char quote = src_[pos_++];
        std::string out;
        while (pos_ < src_.size() && src_[pos_] != quote) {
            if (src_[pos_] == '\\' && pos_ + 1 < src_.size()) ++pos_;
            out.push_back(src_[pos_++]);
        }
        if (pos_ >= src_.size() || src_[pos_] != quote) return std::nullopt;
        ++pos_;
        return out;
    }

    std::optional<ContextValue> read_value() {
        skip_ws();
        if (pos_ >= src_.size()) return std::nullopt;
        if (src_[pos_] == '\'' || src_[pos_] == '"') {
            auto s = read_quoted();
            if (!s) return std::nullopt;
            return ContextValue{std::move(*s)};
        }
        auto ident = read_ident();
        if (!ident) return std::nullopt;
        if (pos_ < src_.size() && src_[pos_] == '+' && (ident->back() == 'e' || ident->back() == 'E') &&
            ident->find_first_not_of("0123456789.eE-") == std::string::npos) {
            const auto sign = pos_++;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
            if (pos_ == sign + 1) return std::nullopt;
            ident->append(src_.substr(sign, pos_ - sign));
        }
        if (*ident == "true") return ContextValue{true};
        if (*ident == "false") return ContextValue{false};
        // Some C++17 standard libraries lack floating-point from_chars. Keep its decimal grammar.
        const std::string_view literal(*ident);
        if (literal.find_first_not_of("0123456789.eE-+") == std::string_view::npos) {
            std::istringstream input(*ident);
            input.imbue(std::locale::classic());
            double number = 0.0;
            if (input >> std::noskipws >> number; input && input.eof() && std::isfinite(number)) {
                // A stream may round a nonzero mantissa all the way to zero without failing.
                const auto mantissa = literal.substr(0, literal.find_first_of("eE"));
                if (number != 0.0 || mantissa.find_first_of("123456789") == std::string_view::npos)
                    return ContextValue{number};
            }
        }
        if (literal.find('+') != std::string_view::npos) return std::nullopt;
        return ContextValue{std::move(*ident)};
    }

    std::shared_ptr<const WhenClause::Node> parse_primary() {
        skip_ws();
        if (consume("(")) {
            if (depth_ >= max_depth_) return nullptr;
            const DepthGuard guard{depth_};
            auto inner = parse_or();
            if (!inner || !consume(")")) return nullptr;
            return inner;
        }
        auto ident = read_ident();
        if (!ident) return nullptr;
        using Kind = WhenClause::Node::Kind;
        constexpr std::pair<std::string_view, Kind> comparisons[] = {
            {"==", Kind::Equals}, {"!=", Kind::NotEquals},
            {"<=", Kind::LessEqual}, {">=", Kind::GreaterEqual},
            {"<", Kind::Less}, {">", Kind::Greater},
        };
        for (const auto& [op, kind] : comparisons) {
            if (!consume(op)) continue;
            auto val = read_value();
            if (!val) return nullptr;
            auto node = std::make_shared<WhenClause::Node>();
            node->kind = kind;
            node->key = std::move(*ident);
            node->value = std::move(*val);
            return node;
        }
        if (consume("=~")) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '/') return nullptr;
            ++pos_;
            std::string pattern;
            bool closed = false;
            while (pos_ < src_.size()) {
                const char ch = src_[pos_++];
                if (ch == '\\' && pos_ < src_.size()) {
                    if (src_[pos_] == '/') {
                        pattern.push_back('/');
                        ++pos_;
                    } else {
                        pattern.push_back('\\');
                        pattern.push_back(src_[pos_++]);
                    }
                    continue;
                }
                if (ch == '/') {
                    closed = true;
                    break;
                }
                pattern.push_back(ch);
            }
            if (!closed) return nullptr;
            auto flags = std::regex_constants::ECMAScript;
            while (pos_ < src_.size() && std::isalpha(static_cast<unsigned char>(src_[pos_]))) {
                if (src_[pos_] == 'i') flags |= std::regex_constants::icase;
                else return nullptr;
                ++pos_;
            }
            try {
                auto node = std::make_shared<WhenClause::Node>();
                node->kind = Kind::Regex;
                node->key = std::move(*ident);
                node->regex.emplace(pattern, flags);
                return node;
            } catch (const std::regex_error&) {
                return nullptr;
            }
        }
        const bool negated = consume_word("not");
        if (consume_word("in")) {
            auto list = read_quoted();
            if (!list) return nullptr;
            auto node = std::make_shared<WhenClause::Node>();
            node->kind = negated ? Kind::NotIn : Kind::In;
            node->key = std::move(*ident);
            std::size_t start = 0;
            while (start <= list->size()) {
                const auto comma = list->find(',', start);
                auto token = list->substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                const auto first = token.find_first_not_of(" \t");
                if (first != std::string::npos) {
                    const auto last = token.find_last_not_of(" \t");
                    node->set_values.push_back(token.substr(first, last - first + 1));
                }
                if (comma == std::string::npos) break;
                start = comma + 1;
            }
            return node;
        }
        if (negated) return nullptr;
        auto node = std::make_shared<WhenClause::Node>();
        if (*ident == "true") {
            node->kind = WhenClause::Node::Kind::True;
            return node;
        }
        if (*ident == "false") {
            auto inner = std::make_shared<WhenClause::Node>();
            inner->kind = WhenClause::Node::Kind::True;
            node->kind = WhenClause::Node::Kind::Not;
            node->left = inner;
            return node;
        }
        node->kind = WhenClause::Node::Kind::Key;
        node->key = std::move(*ident);
        return node;
    }

    std::shared_ptr<const WhenClause::Node> parse_unary() {
        if (consume("!")) {
            if (depth_ >= max_depth_) return nullptr;
            const DepthGuard guard{depth_};
            auto inner = parse_unary();
            if (!inner) return nullptr;
            auto node = std::make_shared<WhenClause::Node>();
            node->kind = WhenClause::Node::Kind::Not;
            node->left = std::move(inner);
            return node;
        }
        return parse_primary();
    }

    std::shared_ptr<const WhenClause::Node> parse_and() {
        auto first = parse_unary();
        if (!first) return nullptr;
        if (!consume("&&")) return first;
        auto node = std::make_shared<WhenClause::Node>();
        node->kind = WhenClause::Node::Kind::And;
        node->children.push_back(std::move(first));
        do {
            auto next = parse_unary();
            if (!next) return nullptr;
            node->children.push_back(std::move(next));
        } while (consume("&&"));
        return node;
    }

    std::shared_ptr<const WhenClause::Node> parse_or() {
        auto first = parse_and();
        if (!first) return nullptr;
        if (!consume("||")) return first;
        auto node = std::make_shared<WhenClause::Node>();
        node->kind = WhenClause::Node::Kind::Or;
        node->children.push_back(std::move(first));
        do {
            auto next = parse_and();
            if (!next) return nullptr;
            node->children.push_back(std::move(next));
        } while (consume("||"));
        return node;
    }

public:
    explicit Parser(std::string_view src) : src_(src) {}

    std::shared_ptr<const WhenClause::Node> parse_root() {
        skip_ws();
        if (pos_ == src_.size()) return nullptr;
        auto root = parse_or();
        skip_ws();
        if (!root || pos_ != src_.size()) return nullptr;
        return root;
    }

    bool at_end() {
        skip_ws();
        return pos_ == src_.size();
    }
};

}

std::optional<WhenClause> WhenClause::parse(std::string_view expression) {
    Parser parser(expression);
    if (parser.at_end()) return WhenClause{};
    auto root = parser.parse_root();
    if (!root) return std::nullopt;
    return WhenClause(std::move(root));
}

bool WhenClause::evaluate(const ContextKeyService& context) const {
    return root_ ? root_->eval(context) : true;
}

}
