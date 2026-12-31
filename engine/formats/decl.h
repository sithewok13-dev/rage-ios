// Parser for the game's text declarations (generated/decls/**.decl) and other files with the same
// syntax, such as .entities. The three styles found in the data all become one tree:
//   assignments:  edit = { spawnflags = 3; item[0] = "a"; }
//   lines:        bumpmap  models/foo_local.tga
//   nested:       state "idle" { destination }
// A node is one statement: its words, plus the statements inside its braces if it has any.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rage {

struct DeclToken {
    enum class Kind : uint8_t { End, Word, String, Symbol };
    Kind kind = Kind::End;
    bool startsLine = false;  // first token on its line
    std::string_view text;    // without the quotes; escapes are left as they are
    size_t offset = 0;        // of the first character, including a quote
};

// Splits text into words, quoted strings and the symbols { } ( ) = ; , and :
// Comments are skipped. The text must outlive the tokens.
class DeclLexer {
public:
    explicit DeclLexer(std::string_view text) : text_(text) {}

    // False at a syntax error (unterminated string or comment). At the end returns an End token.
    bool next(DeclToken& token, std::string& error);
    // Passes over { … } if that comes next, much faster than word by word, and returns where it ends. 0, and nothing is
    // passed, if something else comes next, if it never ends or if there are comments in it: then next() has to tell.
    size_t skipBlock();
    int lineAt(size_t offset) const;

private:
    std::string_view text_;
    size_t pos_ = 0;
};

struct DeclNode {
    std::vector<DeclToken> tokens;  // without the braces and the ; at the end
    std::vector<DeclNode> children;
    bool hasBlock = false;

    // The first word, or empty.
    std::string_view key() const { return tokens.empty() ? std::string_view() : tokens[0].text; }
    // Word n after the key, not counting a = sign. Empty if there is none.
    std::string_view value(size_t n = 0) const;
    // First child with this key, ignoring ASCII case. Later duplicates are in children.
    const DeclNode* child(std::string_view key) const;
    // Follows a path of keys separated by dots, for example "edit.renderModelInfo.model".
    const DeclNode* find(std::string_view path) const;

    // Value of the node at path, or the fallback if it is absent or not of that type.
    std::string_view string(std::string_view path, std::string_view fallback = {}) const;
    double number(std::string_view path, double fallback = 0) const;
    bool boolean(std::string_view path, bool fallback = false) const;  // true/false or a number
};

// A parsed text. root holds the statements at the outermost level; a .decl file has a single
// nameless node there, which body() returns.
class Decl {
public:
    Decl() = default;
    Decl(const Decl&) = delete;  // the nodes point into text_
    Decl& operator=(const Decl&) = delete;

    bool parse(std::string text, std::string& error);
    bool parse(const uint8_t* data, size_t size, std::string& error);

    const std::string& text() const { return text_; }
    const DeclNode& root() const { return root_; }
    const DeclNode& body() const;

private:
    std::string text_;
    DeclNode root_;
};

bool parseDeclNumber(std::string_view text, double& value);

}  // namespace rage
