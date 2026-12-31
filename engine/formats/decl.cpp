#include "decl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace rage {
namespace {

constexpr int kMaxDepth = 200;

// What a character is, looked up: a level has millions of them.
constexpr uint8_t kSpace = 1, kSymbol = 2, kQuote = 4;
constexpr std::array<uint8_t, 256> kinds() {
    std::array<uint8_t, 256> k{};
    for (size_t c = 0; c <= ' '; ++c) k[c] = kSpace;
    for (const char c : {'{', '}', '(', ')', '=', ';', ',', ':'}) k[uint8_t(c)] = kSymbol;
    k[uint8_t('"')] = kQuote;
    return k;
}
constexpr std::array<uint8_t, 256> kKinds = kinds();
bool isSymbol(char c) { return kKinds[uint8_t(c)] == kSymbol; }
bool isSpace(char c) { return kKinds[uint8_t(c)] == kSpace; }
char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

bool sameKey(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

bool isSymbol(const DeclToken& t, char c) { return t.kind == DeclToken::Kind::Symbol && t.text[0] == c; }

class Parser {
public:
    Parser(DeclLexer& lexer, std::string& error) : lexer_(lexer), error_(error) {}

    bool parse(DeclNode& root) { return advance() && block(root.children, 0); }

private:
    bool advance() { return lexer_.next(token_, error_); }

    bool fail(const char* what) {
        error_ = "line " + std::to_string(lexer_.lineAt(token_.offset)) + ": " + what;
        return false;
    }

    // Reads statements up to the closing brace, or up to the end of the text at depth 0.
    bool block(std::vector<DeclNode>& out, int depth) {
        if (depth > kMaxDepth) return fail("blocks are nested too deeply");
        for (;;) {
            if (token_.kind == DeclToken::Kind::End) return depth == 0 || fail("missing }");
            if (isSymbol(token_, '}')) {
                if (depth == 0) return fail("unexpected }");
                return advance();
            }
            if (isSymbol(token_, ';')) {
                if (!advance()) return false;
                continue;
            }
            out.emplace_back();
            if (!statement(out.back(), depth)) return false;
        }
    }

    bool statement(DeclNode& node, int depth) {
        while (token_.kind != DeclToken::Kind::End && !isSymbol(token_, '}')) {
            if (isSymbol(token_, ';')) return advance();
            if (isSymbol(token_, '{')) {
                node.hasBlock = true;
                return advance() && block(node.children, depth + 1);
            }
            // A line ends a statement, unless an assignment is still waiting for its value. An
            // opening brace on the next line was handled above.
            if (token_.startsLine && !node.tokens.empty() && !isSymbol(node.tokens.back(), '=') &&
                !isSymbol(token_, '='))
                return true;
            if (node.tokens.empty()) node.tokens.reserve(3);  // most are a name, a sign and a value
            node.tokens.push_back(token_);
            if (!advance()) return false;
        }
        return true;
    }

    DeclLexer& lexer_;
    std::string& error_;
    DeclToken token_;
};

}  // namespace

bool DeclLexer::next(DeclToken& token, std::string& error) {
    token = DeclToken();
    token.startsLine = pos_ == 0;
    const size_t size = text_.size();
    for (;;) {
        while (pos_ < size && isSpace(text_[pos_])) token.startsLine |= text_[pos_] == '\n' || text_[pos_] == '\r', ++pos_;  // one of the game's files has only the latter
        if (pos_ + 1 >= size || text_[pos_] != '/') break;
        if (text_[pos_ + 1] == '/') {
            while (pos_ < size && text_[pos_] != '\n') ++pos_;
        } else if (text_[pos_ + 1] == '*') {
            const size_t end = text_.find("*/", pos_ + 2);
            if (end == std::string_view::npos) {
                error = "line " + std::to_string(lineAt(pos_)) + ": unterminated comment";
                return false;
            }
            token.startsLine |= text_.substr(pos_, end - pos_).find('\n') != std::string_view::npos;
            pos_ = end + 2;
        } else {
            break;
        }
    }
    token.offset = pos_;
    if (pos_ >= size) return true;

    if (text_[pos_] == '"') {
        size_t end = pos_ + 1;
        while (end < size && text_[end] != '"') end += text_[end] == '\\' ? 2 : 1;
        if (end >= size) {
            error = "line " + std::to_string(lineAt(pos_)) + ": unterminated string";
            return false;
        }
        token.kind = DeclToken::Kind::String;
        token.text = text_.substr(pos_ + 1, end - pos_ - 1);
        pos_ = end + 1;
        return true;
    }
    if (isSymbol(text_[pos_])) {
        token.kind = DeclToken::Kind::Symbol;
        token.text = text_.substr(pos_++, 1);
        return true;
    }
    const size_t start = pos_;
    while (pos_ < size && !kKinds[uint8_t(text_[pos_])]) ++pos_;
    token.kind = DeclToken::Kind::Word;
    token.text = text_.substr(start, pos_ - start);
    return true;
}

size_t DeclLexer::skipBlock() {
    const size_t size = text_.size();
    size_t at = pos_;
    while (at < size && isSpace(text_[at])) ++at;
    if (at >= size || text_[at] != '{') return 0;
    int depth = 0;
    for (; at < size; ++at) {
        const char c = text_[at];
        const uint8_t kind = kKinds[uint8_t(c)];
        if (kind == kSymbol) {
            depth += c == '{' ? 1 : c == '}' ? -1 : 0;
            if (!depth) return pos_ = at + 1;
        } else if (kind == kQuote) {
            for (++at; at < size && text_[at] != '"';) at += text_[at] == '\\' ? 2 : 1;
        } else if (!kind) {
            // Only what begins with it is a comment: "a/b//c" is a word.
            if (c == '/' && at + 1 < size && (text_[at + 1] == '/' || text_[at + 1] == '*')) return 0;
            while (at + 1 < size && !kKinds[uint8_t(text_[at + 1])]) ++at;
        }
    }
    return 0;
}

int DeclLexer::lineAt(size_t offset) const {
    return 1 + int(std::count(text_.begin(), text_.begin() + std::ptrdiff_t(std::min(offset, text_.size())), '\n'));
}

std::string_view DeclNode::value(size_t n) const {
    size_t i = 1;
    if (i < tokens.size() && isSymbol(tokens[i], '=')) ++i;
    return n < tokens.size() && i < tokens.size() - n ? tokens[i + n].text : std::string_view();
}

const DeclNode* DeclNode::child(std::string_view name) const {
    for (const DeclNode& c : children)
        if (!c.tokens.empty() && sameKey(c.key(), name)) return &c;
    return nullptr;
}

const DeclNode* DeclNode::find(std::string_view path) const {
    const DeclNode* node = this;
    while (node && !path.empty()) {
        const size_t dot = path.find('.');
        node = node->child(path.substr(0, dot));
        path = dot == std::string_view::npos ? std::string_view() : path.substr(dot + 1);
    }
    return node;
}

std::string_view DeclNode::string(std::string_view path, std::string_view fallback) const {
    const DeclNode* node = find(path);
    return node && node->tokens.size() > 1 ? node->value() : fallback;
}

double DeclNode::number(std::string_view path, double fallback) const {
    double v;
    return parseDeclNumber(string(path), v) ? v : fallback;
}

bool DeclNode::boolean(std::string_view path, bool fallback) const {
    const std::string_view s = string(path);
    if (sameKey(s, "true")) return true;
    if (sameKey(s, "false")) return false;
    double v;
    return parseDeclNumber(s, v) ? v != 0 : fallback;
}

bool Decl::parse(std::string text, std::string& error) {
    root_ = DeclNode();
    text_ = std::move(text);
    // Every shipped declaration is plain text, so anything else is the wrong kind of file.
    if (text_.find('\0') != std::string::npos) {
        error = "not a text file";
        return false;
    }
    DeclLexer lexer(text_);
    if (Parser(lexer, error).parse(root_)) return true;
    root_ = DeclNode();
    return false;
}

bool Decl::parse(const uint8_t* data, size_t size, std::string& error) {
    return parse(std::string(reinterpret_cast<const char*>(data), size), error);
}

const DeclNode& Decl::body() const {
    if (root_.children.size() == 1 && root_.children[0].hasBlock && root_.children[0].tokens.empty())
        return root_.children[0];
    return root_;
}

// Written out because strtod and friends depend on the locale and need a terminated string.
bool parseDeclNumber(std::string_view s, double& value) {
    size_t i = 0;
    const bool negative = !s.empty() && s[0] == '-';
    if (!s.empty() && (s[0] == '-' || s[0] == '+')) ++i;
    double mantissa = 0;
    int digits = 0, scale = 0;
    bool point = false;
    for (; i < s.size(); ++i) {
        if (s[i] >= '0' && s[i] <= '9') {
            mantissa = mantissa * 10 + (s[i] - '0');
            ++digits;
            if (point) --scale;
        } else if (s[i] == '.' && !point) {
            point = true;
        } else {
            break;
        }
    }
    if (!digits) return false;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        const bool minus = i < s.size() && s[i] == '-';
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        if (i == s.size()) return false;
        int exponent = 0;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) exponent = std::min(exponent * 10 + (s[i] - '0'), 9999);
        scale += minus ? -exponent : exponent;
    }
    if (i < s.size() && (s[i] == 'f' || s[i] == 'F')) ++i;  // 1.5f
    if (i != s.size()) return false;
    value = scale < 0 ? mantissa / std::pow(10.0, -scale) : mantissa * std::pow(10.0, scale);
    if (negative) value = -value;
    return std::isfinite(value);
}

}  // namespace rage
