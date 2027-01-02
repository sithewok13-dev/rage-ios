#include "engine/game/world/script_program.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "engine/game/world/fields.h"
#include "engine/game/world/state_io.h"

namespace rage::game {

// ---- Values.

bool ScriptValue::truth() const {
    switch (kind) {
    case Kind::None: return false;
    case Kind::Number: return number != 0;
    case Kind::Vector: return lengthSq(vector) > 0;
    case Kind::Text: return !text.empty();
    case Kind::Entity: return true;
    }
    return false;
}

double ScriptValue::asNumber() const {
    if (kind == Kind::Number) return number;
    if (kind == Kind::Text) {
        const double v = std::strtod(text.c_str(), nullptr);
        return std::isfinite(v) ? v : 0;
    }
    return kind == Kind::Entity ? 1 : 0;
}

std::string ScriptValue::asText() const {
    char s[96];
    if (kind == Kind::Text) return text;
    if (kind == Kind::Number) {
        if (number == std::floor(number) && std::fabs(number) < 1e15) std::snprintf(s, sizeof s, "%.0f", number + 0.0);
        else std::snprintf(s, sizeof s, "%f", number);
        return s;
    }
    if (kind == Kind::Vector) {
        std::snprintf(s, sizeof s, "%g %g %g", double(vector.x), double(vector.y), double(vector.z));
        return s;
    }
    return {};
}

ScriptValue scriptOperation(char op, const ScriptValue& a, const ScriptValue& b) {
    using Kind = ScriptValue::Kind;
    constexpr size_t kLongest = 4096;
    const auto finite = [](double v) { return ScriptValue::of(std::isfinite(v) ? v : 0); };
    const auto vec = [](Vec3 v) { return ScriptValue::of(isFinite(v) ? v : Vec3{}); };
    if (op == '=') {
        if (a.kind == Kind::Entity || b.kind == Kind::Entity) return ScriptValue::of(a.kind == b.kind && a.entity == b.entity);
        if (a.kind == Kind::Text && b.kind == Kind::Text) return ScriptValue::of(a.text == b.text);
        if (a.kind == Kind::Vector && b.kind == Kind::Vector) return ScriptValue::of(lengthSq(a.vector - b.vector) == 0);
        return ScriptValue::of(a.asNumber() == b.asNumber());
    }
    if (op == '+' && (a.kind == Kind::Text || b.kind == Kind::Text)) return ScriptValue::of((a.asText() + b.asText()).substr(0, kLongest));
    if (a.kind == Kind::Vector || b.kind == Kind::Vector) {
        const Vec3 v = a.vector, w = b.vector;
        if (a.kind == b.kind) {
            if (op == '+') return vec(v + w);
            if (op == '-') return vec(v - w);
            if (op == '*') return finite(double(dot(v, w)));
        } else if (op == '*') {
            return vec(a.kind == Kind::Vector ? v * float(b.asNumber()) : w * float(a.asNumber()));
        } else if (op == '/' && a.kind == Kind::Vector && b.asNumber() != 0) {
            return vec(v * float(1 / b.asNumber()));
        }
        return a.kind == Kind::Vector ? a : b;
    }
    const double x = a.asNumber(), y = b.asNumber();
    const auto whole = [](double v) { return int64_t(std::max(-4e15, std::min(4e15, v))); };
    switch (op) {
    case '+': return finite(x + y);
    case '-': return finite(x - y);
    case '*': return finite(x * y);
    case '/': return finite(y != 0 ? x / y : 0);
    case '%': return finite(y != 0 ? std::fmod(x, y) : 0);
    case '&': return finite(double(whole(x) & whole(y)));
    case '|': return finite(double(whole(x) | whole(y)));
    case '<': return ScriptValue::of(x < y);
    case '>': return ScriptValue::of(x > y);
    case 'l': return ScriptValue::of(x <= y);
    case 'g': return ScriptValue::of(x >= y);
    default: return {};
    }
}

ScriptValue scriptConvert(ScriptValue v, ScriptProgram::Type type) {
    using Type = ScriptProgram::Type;
    using Kind = ScriptValue::Kind;
    switch (type) {
    case Type::Void: return {};
    case Type::Float: return ScriptValue::of(v.asNumber());
    case Type::Int: return ScriptValue::of(std::trunc(v.asNumber()) + 0.0);
    case Type::Bool: return ScriptValue::of(v.truth());
    case Type::Vector:
        if (v.kind != Kind::Vector) return ScriptValue::of(Vec3{});
        return v;
    case Type::Text: return v.kind == Kind::Text ? std::move(v) : ScriptValue::of(v.asText());
    case Type::Entity:
        if (v.kind != Kind::Entity) return {};
        return v;
    }
    return {};
}

// ---- Reading.

namespace {

struct Token {
    enum class Kind : uint8_t { End, Name, Number, Text, Vector, Entity, Mark };
    Kind kind = Kind::End;
    std::string text;
    double number = 0;
    Vec3 vector;
    int line = 0;
};

struct Failure {
    std::string what;
    int line;
};

std::vector<Token> tokensOf(std::string_view s) {
    std::vector<Token> all;
    std::map<std::string, std::vector<Token>> defined;
    int line = 1;
    size_t i = 0;
    const auto at = [&](size_t k) { return k < s.size() ? s[k] : '\0'; };
    const auto letter = [](char c) { return std::isalpha(uint8_t(c)) || c == '_'; };
    const auto digit = [](char c) { return std::isdigit(uint8_t(c)) != 0; };
    while (i < s.size()) {
        const char c = s[i];
        if (c == '\n') ++line, ++i;
        else if (std::isspace(uint8_t(c)) || c == '\0') ++i;
        else if (c == '/' && at(i + 1) == '/') {
            while (i < s.size() && s[i] != '\n') ++i;
        } else if (c == '/' && at(i + 1) == '*') {
            for (i += 2; i < s.size() && !(s[i] == '*' && at(i + 1) == '/'); ++i) line += s[i] == '\n';
            i = std::min(s.size(), i + 2);
        } else if (c == '#') {
            // #define NAME VALUE: the value stands for the name from here on. The ones with parameters are left out.
            if (s.compare(i, 7, "#define") == 0 && (at(i + 7) == ' ' || at(i + 7) == '\t')) {
                size_t k = i + 7;
                while (at(k) == ' ' || at(k) == '\t') ++k;
                std::string n;
                while (letter(at(k)) || digit(at(k))) n += s[k++];
                const std::string_view line_ = s.substr(k, std::min(s.find('\n', k), s.size()) - k);
                if (!n.empty() && at(k) != '(' && line_.find('\\') == std::string_view::npos && line_.find('#') == std::string_view::npos) {
                    std::vector<Token> value = tokensOf(line_);
                    value.pop_back();  // its end
                    if (value.size() <= 32) defined[n] = std::move(value);
                }
            }
            // Other files hold only what every level may use; the machine brings that itself.
            while (i < s.size() && s[i] != '\n') {
                if (s[i] == '\\' && at(i + 1) == '\n') ++i, ++line;
                ++i;
            }
        } else {
            Token t;
            t.line = line;
            if (letter(c) || (c == '$' && (letter(at(i + 1)) || digit(at(i + 1))))) {
                t.kind = c == '$' ? Token::Kind::Entity : Token::Kind::Name;
                i += c == '$';
                while (letter(at(i)) || digit(at(i)) || (t.kind == Token::Kind::Entity && at(i) == '/' && letter(at(i + 1)))) t.text += s[i++];
                if (const auto d = t.kind == Token::Kind::Name ? defined.find(t.text) : defined.end(); d != defined.end()) {
                    for (Token v : d->second) v.line = line, all.push_back(std::move(v));
                    continue;
                }
            } else if (digit(c) || (c == '.' && digit(at(i + 1)))) {
                t.kind = Token::Kind::Number;
                while (digit(at(i)) || at(i) == '.') t.text += s[i++];
                if (at(i) == 'f') ++i;
                t.number = std::strtod(t.text.c_str(), nullptr);
                if (!std::isfinite(t.number)) t.number = 0;
            } else if (c == '"' || c == '\'') {
                for (++i; i < s.size() && s[i] != c; ++i) {
                    if (s[i] == '\n') ++line;
                    if (s[i] == '\\' && i + 1 < s.size()) ++i;
                    t.text += s[i];
                }
                ++i;
                t.kind = c == '"' ? Token::Kind::Text : Token::Kind::Vector;
                if (c == '\'') {
                    const char* p = t.text.c_str();
                    for (int k = 0; k < 3; ++k) {
                        char* end = nullptr;
                        const float v = std::strtof(p, &end);
                        t.vector[k] = std::isfinite(v) ? v : 0;
                        p = end;
                    }
                }
            } else {
                t.kind = Token::Kind::Mark;
                t.text = c;
                static const char* const pairs[] = {"==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "::", "|=", "&="};
                for (const char* p : pairs)
                    if (p[0] == c && p[1] == at(i + 1)) t.text = p;
                i += t.text.size();
            }
            all.push_back(std::move(t));
        }
    }
    Token end;
    end.line = line;
    all.push_back(end);
    return all;
}

using Op = ScriptProgram::Op;
using Type = ScriptProgram::Type;

const std::map<std::string, double>& constantNames() {
    namespace c = script_constant;
    static const std::map<std::string, double> all = {
        {"true", 1}, {"false", 0}, {"TRUE", 1}, {"FALSE", 0}, {"NULL", 0}, {"null_entity", 0},
        {"DIR_UP", c::kUp}, {"DIR_DOWN", c::kDown}, {"DIR_LEFT", c::kLeft}, {"DIR_RIGHT", c::kRight}, {"DIR_FORWARD", c::kForward}, {"DIR_BACK", c::kBack},
        {"DIR_REL_UP", c::kOwnUp}, {"DIR_REL_DOWN", c::kOwnDown}, {"DIR_REL_LEFT", c::kOwnLeft}, {"DIR_REL_RIGHT", c::kOwnRight}, {"DIR_REL_FORWARD", c::kOwnForward}, {"DIR_REL_BACK", c::kOwnBack},
        {"AIACTION_FALSE", 0}, {"AIACTION_TRUE", 1}, {"TURN_NONE", 0}, {"TURN_LEFT", 1}, {"TURN_RIGHT", 2},
        {"AISUBWEB_COMBAT", 1}, {"AIMPOINT_ORIGIN", 0}, {"AIMPOINT_HEAD", 1}, {"AIEVENT_PLAYER_INTERACTION", c::kPlayerComes},
        {"AIANIMWAIT_DONT_WAIT", 0}, {"AIANIMWAIT_WAIT_FOR_DEST_TO_START_BLEND", 1}, {"AIANIMWAIT_WAIT_FOR_DEST_TO_FINISH_BLEND", 2},
        {"CONTENTS_SOLID", c::kSolid},
        {"X_AXIS", 0}, {"Y_AXIS", 1}, {"Z_AXIS", 2},
        {"ENTITYTYPE_LIVINGAI", c::kLivingAi}, {"ENTITYTYPE_DEADAI", c::kDeadAi},
        {"GAME_FPS", 60}, {"M_PI", 3.14159265358979323846}};
    return all;
}

}  // namespace

class ScriptReader {
public:
    ScriptReader(ScriptProgram& to, std::string_view text, bool derives) : p_(to), t_(tokensOf(text)), derives_(derives) {}

    void all() {
        while (now().kind != Kind::End) {
            const size_t before = at_;
            try {
                top();
            } catch (const Failure& f) {
                problem(f, "");
                at_ = std::max(at_, before + 1);
                // On from the next end of something.
                while (now().kind != Kind::End && !is(";") && !is("}")) ++at_;
                if (now().kind != Kind::End) ++at_;
            }
        }
        ScriptProgram::Function begin;
        begin.name = "(globals)";
        p_.beginning_ = int(p_.functions_.size());
        p_.functions_.push_back(begin);
        for (const auto& [slot, from] : first_) piece(p_.beginning_, from, slot);
        finish(p_.beginning_);
        for (const Body& b : bodies_) piece(b.function, b.from, -1);
    }

private:
    using Kind = Token::Kind;
    struct Body {
        int function;
        size_t from;
    };
    // Something that has a value, or a place for one, whose code is only partly written so far.
    struct Place {
        enum class Kind : uint8_t { Value, Local, Member, Global, Field } kind = Kind::Value;
        int slot = 0, part = -1;
        Type type = Type::Float;
    };

    const Token& now() const { return t_[at_]; }
    const Token& ahead(size_t n = 1) const { return t_[std::min(at_ + n, t_.size() - 1)]; }
    bool is(const char* mark) const { return now().kind == Kind::Mark && now().text == mark; }
    bool word(const char* name) const { return now().kind == Kind::Name && now().text == name; }
    void next() { at_ = std::min(at_ + 1, t_.size() - 1); }
    bool skip(const char* mark) {
        if (!is(mark)) return false;
        next();
        return true;
    }
    [[noreturn]] void stop(const std::string& what) const { throw Failure{what, now().line}; }
    void want(const char* mark) {
        if (!skip(mark)) stop(std::string("a ") + mark + " is missing before " + (now().text.empty() ? "the end" : now().text));
    }
    std::string name() {
        if (now().kind != Kind::Name) stop("a name is missing");
        std::string s = now().text;
        next();
        return s;
    }
    void problem(const Failure& f, const std::string& where) {
        if (p_.problems_.size() < 100) p_.problems_.push_back("line " + std::to_string(f.line) + (where.empty() ? "" : " in " + where) + ": " + f.what);
    }

    bool typeNamed(const std::string& s, Type& out) const {
        static const std::map<std::string, Type> all = {{"void", Type::Void}, {"float", Type::Float}, {"int", Type::Int}, {"boolean", Type::Bool},
                                                        {"vector", Type::Vector}, {"string", Type::Text}, {"decl", Type::Text}, {"entity", Type::Entity},
                                                        {"list", Type::Entity}};  // nothing is ever put into one: like nobody
        const auto it = all.find(s);
        if (it != all.end()) return out = it->second, true;
        for (const ScriptProgram::Object& o : p_.objects_)
            if (o.name == s) return out = Type::Entity, true;
        return false;
    }
    bool typeHere(Type& out) const { return now().kind == Kind::Name && typeNamed(now().text, out); }

    void skipBlock() {  // at its {
        int depth = 0;
        do {
            if (now().kind == Kind::End) stop("a } is missing");
            depth += is("{") ? 1 : is("}") ? -1 : 0;
            next();
        } while (depth > 0);
    }

    // ---- What is outside of functions.

    int functionNamed(const std::string& full, int object) {
        const auto [it, fresh] = p_.functionOf_.try_emplace(full, int(p_.functions_.size()));
        if (fresh) {
            ScriptProgram::Function f;
            f.name = full, f.object = object;
            p_.functions_.push_back(std::move(f));
        }
        return it->second;
    }
    void parameters(int function) {  // after the (
        std::vector<ScriptProgram::Variable> list;
        while (!skip(")")) {
            if (word("void") && ahead().text == ")") {
                next();
                continue;
            }
            Type t;
            if (!typeHere(t)) stop("not a type: " + now().text);
            next();
            list.push_back({now().kind == Kind::Name ? name() : "", t});
            if (!is(")")) want(",");
        }
        p_.functions_[size_t(function)].parameters = list.size();
        p_.functions_[size_t(function)].locals = std::move(list);
    }
    void top() {
        if (skip(";")) return;
        if (word("object")) return next(), object();
        if (word("scriptEvent")) {
            while (now().kind != Kind::End && !skip(";")) next();
            return;
        }
        Type type;
        if (!typeHere(type)) stop("not expected here: " + now().text);
        next();
        std::string n = name();
        int owner = -1;
        if (skip("::")) {
            for (size_t i = 0; i < p_.objects_.size(); ++i)
                if (p_.objects_[i].name == n) owner = int(i);
            if (owner < 0) stop("no object " + n);
            const std::string m = name();
            n += "::" + m;
            p_.objects_[size_t(owner)].methods[m] = functionNamed(n, owner);
        }
        if (skip("(")) {
            const int f = functionNamed(n, owner);
            parameters(f);
            if (skip(";")) return;
            if (!is("{")) stop("no body for " + n);
            bodies_.push_back({f, at_});
            return skipBlock();
        }
        for (;;) {
            p_.globals_.push_back({n, type});
            if (skip("=")) {
                first_.emplace_back(int(p_.globals_.size() - 1), at_);
                while (!is(";") && !is(",")) {
                    if (now().kind == Kind::End) stop("a ; is missing");
                    next();
                }
            }
            if (!skip(",")) break;
            n = name();
        }
        want(";");
    }
    void object() {
        const int index = int(p_.objects_.size());
        p_.objects_.emplace_back().name = name();
        if (skip(":")) {  // what it is made from
            const std::string from = name();
            for (int i = 0; derives_ && i < index; ++i)
                if (p_.objects_[size_t(i)].name == from) p_.objects_[size_t(index)].base = i;
            if (const int b = p_.objects_[size_t(index)].base; b >= 0) p_.objects_[size_t(index)].members = p_.objects_[size_t(b)].members;
        }
        if (skip(";")) return;
        want("{");
        while (!skip("}")) {
            Type type;
            if (!typeHere(type)) stop("not a type: " + now().text);
            next();
            do {
                const std::string n = name();
                if (skip("(")) {
                    const int f = functionNamed(p_.objects_[size_t(index)].name + "::" + n, index);
                    p_.objects_[size_t(index)].methods[n] = f;
                    parameters(f);
                } else {
                    p_.objects_[size_t(index)].members.push_back({n, type});
                }
            } while (skip(","));
            want(";");
        }
        skip(";");
    }

    // ---- Code.

    void piece(int function, size_t from, int global) {
        at_ = from, f_ = function;
        ScriptProgram::Function& f = p_.functions_[size_t(function)];
        std::vector<ScriptProgram::Instruction> kept = f.code;
        scopes_.assign(1, {});
        breaks_.clear(), continues_.clear(), loops_ = 0, depth_ = 0;
        for (size_t i = 0; i < f.locals.size(); ++i) scopes_[0][f.locals[i].name] = int(i);
        try {
            if (global >= 0) {
                expression();
                emit(Op::SetGlobal, global);
            } else {
                block();
                finish(function);
            }
        } catch (const Failure& e) {
            problem(e, p_.functions_[size_t(function)].name);
            p_.functions_[size_t(function)].code = std::move(kept);
        }
    }
    void finish(int function) {
        f_ = function;
        emit(Op::Push, constant({}));
        emit(Op::Return);
    }

    ScriptProgram::Function& f() { return p_.functions_[size_t(f_)]; }
    size_t emit(Op op, int a = 0, int b = 0) {
        f().code.push_back({op, a, b});
        return f().code.size() - 1;
    }
    int here() { return int(f().code.size()); }
    void land(size_t jump) { f().code[jump].a = here(); }
    int constant(ScriptValue v) {
        p_.constants_.push_back(std::move(v));
        return int(p_.constants_.size() - 1);
    }
    int named(const std::string& s) {
        const auto [it, fresh] = nameOf_.try_emplace(s, int(p_.names_.size()));
        if (fresh) p_.names_.push_back(s);
        return it->second;
    }

    struct Deeper {
        explicit Deeper(ScriptReader& r) : r_(r) {
            if (++r.depth_ > 200) r.stop("nested too deeply");
        }
        ~Deeper() { --r_.depth_; }
        ScriptReader& r_;
    };

    void block() {
        want("{");
        scopes_.emplace_back();
        while (!skip("}")) {
            if (now().kind == Kind::End) stop("a } is missing");
            statement();
        }
        scopes_.pop_back();
    }

    void statement() {
        const Deeper deeper(*this);
        if (is("{")) return block();
        if (skip(";")) return;
        if (word("if")) {
            next(), want("("), expression(), want(")");
            const size_t no = emit(Op::JumpIfNot);
            statement();
            if (!word("else")) return land(no);
            next();
            const size_t over = emit(Op::Jump);
            land(no);
            statement();
            return land(over);
        }
        if (word("while")) {
            next(), want("(");
            const int again = here();
            expression(), want(")");
            const size_t out = emit(Op::JumpIfNot);
            loop([&] { statement(); });
            for (size_t c : takeFrom(continues_)) f().code[c].a = again;
            emit(Op::Jump, again);
            land(out);
            for (size_t b : takeFrom(breaks_)) land(b);
            return;
        }
        if (word("do")) {
            next();
            const int again = here();
            loop([&] { statement(); });
            for (size_t c : takeFrom(continues_)) land(c);
            if (!word("while")) stop("a while is missing");
            next(), want("("), expression(), want(")"), want(";");
            const size_t out = emit(Op::JumpIfNot);
            emit(Op::Jump, again);
            land(out);
            for (size_t b : takeFrom(breaks_)) land(b);
            return;
        }
        if (word("for")) {
            next(), want("(");
            scopes_.emplace_back();
            if (!is(";")) simple();
            want(";");
            const int again = here();
            if (is(";")) emit(Op::Push, constant(ScriptValue::of(1.0)));
            else expression();
            want(";");
            const size_t out = emit(Op::JumpIfNot);
            const size_t step = at_;
            int depth = 0;
            while (depth > 0 || !is(")")) {
                if (now().kind == Kind::End) stop("a ) is missing");
                depth += is("(") ? 1 : is(")") ? -1 : 0;
                next();
            }
            next();
            loop([&] { statement(); });
            for (size_t c : takeFrom(continues_)) land(c);
            const size_t after = at_;
            at_ = step;
            if (!is(")")) simple();
            at_ = after;
            emit(Op::Jump, again);
            land(out);
            for (size_t b : takeFrom(breaks_)) land(b);
            scopes_.pop_back();
            return;
        }
        if (word("break") || word("continue")) {
            if (loops_ == 0) stop("not in a loop");
            (word("break") ? breaks_ : continues_).emplace_back(loops_, emit(Op::Jump));
            next();
            return want(";");
        }
        if (word("return")) {
            next();
            if (is(";")) emit(Op::Push, constant({}));
            else expression();
            emit(Op::Return);
            return want(";");
        }
        simple();
        want(";");
    }
    template <class F>
    void loop(F&& body) {
        ++loops_;
        body();
    }
    // The jumps of the innermost loop; taking the second kind ends it.
    std::vector<size_t> takeFrom(std::vector<std::pair<int, size_t>>& list) {
        std::vector<size_t> out;
        while (!list.empty() && list.back().first == loops_) out.push_back(list.back().second), list.pop_back();
        if (&list == &breaks_) --loops_;
        return out;
    }

    // A declaration, an assignment or a call.
    void simple() {
        Type type;
        if (typeHere(type) && ahead().kind == Kind::Name) {
            next();
            do {
                const std::string n = name();
                const int slot = int(f().locals.size());
                f().locals.push_back({n, type});
                if (skip("=")) expression(), emit(Op::SetLocal, slot);
                scopes_.back()[n] = slot;
            } while (skip(","));
            return;
        }
        // Only the names of places may stand before an assignment; the rest is an expression.
        const Place place = prefix();
        static const std::pair<const char*, char> kinds[] = {{"=", 0}, {"+=", '+'}, {"-=", '-'}, {"*=", '*'}, {"/=", '/'}, {"|=", '|'}, {"&=", '&'}};
        for (const auto& [mark, op] : kinds)
            if (skip(mark)) return assign(place, op, false);
        if (is("++") || is("--")) {
            const char op = is("++") ? '+' : '-';
            next();
            return assign(place, op, true);
        }
        load(place);
        rest(0);
        emit(Op::Drop);
    }

    void assign(const Place& to, char op, bool one) {
        if (to.kind == Place::Kind::Value) stop("nothing that could be set");
        const auto value = [&] {
            if (one) emit(Op::Push, constant(ScriptValue::of(1.0)));
            else if (now().kind == Kind::Name && ahead().kind == Kind::Mark && ahead().text == "=") several();
            else expression();
            if (op) emit(Op::Two, op);
        };
        if (to.kind == Place::Kind::Field) {
            if (op) emit(Op::Copy), emit(Op::Field, to.slot);
            value();
            emit(Op::SetField, to.slot);
            return;
        }
        Place whole = to;
        whole.part = -1;
        if (to.part >= 0) load(whole);
        if (op) load(to);
        value();
        if (to.part >= 0) emit(Op::SetPart, to.part);
        emit(to.kind == Place::Kind::Local ? Op::SetLocal : to.kind == Place::Kind::Member ? Op::SetMember : Op::SetGlobal, to.slot);
    }

    // The rest of a = b = c: b gets it first, and then its value is what a gets.
    void several() {
        const Deeper deeper(*this);
        const Place place = prefix();
        want("=");
        assign(place, 0, false);
        load(place);
    }

    void load(const Place& p) {
        switch (p.kind) {
        case Place::Kind::Value: return;
        case Place::Kind::Local: emit(Op::Local, p.slot); break;
        case Place::Kind::Member: emit(Op::Member, p.slot); break;
        case Place::Kind::Global: emit(Op::Global, p.slot); break;
        case Place::Kind::Field: emit(Op::Field, p.slot); return;
        }
        if (p.part >= 0) emit(Op::Part, p.part);
    }

    void expression() {
        const Deeper deeper(*this);
        load(prefix());
        rest(0);
    }

    // The operators after what is already there, as far as they bind at least as tightly as `least`.
    void rest(int least) {
        static const struct { const char* mark; int tight; char op; } all[] = {
            {"||", 1, 0}, {"&&", 2, 0}, {"|", 3, '|'}, {"&", 4, '&'}, {"==", 5, '='}, {"!=", 5, '!'}, {"<", 6, '<'}, {">", 6, '>'},
            {"<=", 6, 'l'}, {">=", 6, 'g'}, {"+", 7, '+'}, {"-", 7, '-'}, {"*", 8, '*'}, {"/", 8, '/'}, {"%", 8, '%'}};
        for (;;) {
            int which = -1;
            for (size_t i = 0; i < std::size(all); ++i)
                if (is(all[i].mark)) which = int(i);
            if (which < 0 || all[which].tight < least || all[which].tight == 0) return;
            const auto& o = all[which];
            next();
            const auto right = [&] {
                const Deeper deeper(*this);
                load(prefix());
                rest(o.tight + 1);
            };
            if (o.op) {
                right();
                emit(Op::Two, o.op == '!' ? '=' : o.op);
                if (o.op == '!') emit(Op::Not);
                continue;
            }
            // The right side only counts, and only runs, if the left one leaves it open.
            const bool both = o.tight == 2;
            emit(Op::Truth), emit(Op::Copy);
            if (!both) emit(Op::Not);
            const size_t known = emit(Op::JumpIfNot);
            emit(Op::Drop);
            right();
            emit(Op::Truth);
            land(known);
        }
    }

    Place prefix() {
        const Deeper deeper(*this);
        if (is("!") || is("-") || is("~")) {
            const Op op = is("!") ? Op::Not : is("-") ? Op::Negative : Op::Invert;
            next();
            load(prefix());
            emit(op);
            return {};
        }
        skip("+");
        if (word("thread")) {
            next();
            load(prefix());
            ScriptProgram::Instruction& last = f().code.back();
            if (last.op != Op::Function && last.op != Op::Own && last.op != Op::Method) stop("only functions can be threads");
            last.b |= ScriptProgram::kThread;
            return {};
        }
        Place p = primary();
        while (skip(".")) {
            const std::string n = name();
            load(p);
            if (skip("(")) {
                const int count = arguments();
                emit(Op::Method, named(n), count);
                p = {};
            } else {
                p = {};
                p.kind = Place::Kind::Field, p.slot = named(n);
            }
        }
        return p;
    }

    int arguments() {  // after the (
        int count = 0;
        while (!skip(")")) {
            expression();
            ++count;
            if (!is(")")) want(",");
        }
        if (count > 32) stop("too many arguments");
        return count;
    }

    Place primary() {
        const Token t = now();
        next();
        switch (t.kind) {
        case Kind::Number: emit(Op::Push, constant(ScriptValue::of(t.number))); return {};
        case Kind::Text: emit(Op::Push, constant(ScriptValue::of(t.text))); return {};
        case Kind::Vector: emit(Op::Push, constant(ScriptValue::of(t.vector))); return {};
        case Kind::Entity: emit(Op::Named, named(t.text)); return {};
        case Kind::Mark:
            if (t.text == "(") {
                expression();
                want(")");
                return {};
            }
            if (t.text == "@") {
                name(), want("(");
                if (now().kind != Kind::Text) stop("the name of a decl is missing");
                emit(Op::Push, constant(ScriptValue::of(now().text)));
                next(), want(")");
                return {};
            }
            break;
        case Kind::Name: return known(t.text);
        case Kind::End: break;
        }
        --at_;
        stop("not expected here: " + (t.text.empty() ? "the end" : t.text));
    }

    Place variable(const std::string& n) {
        Place p;
        for (size_t i = scopes_.size(); i-- > 0;)
            if (const auto it = scopes_[i].find(n); it != scopes_[i].end())
                return p.kind = Place::Kind::Local, p.slot = it->second, p.type = f().locals[size_t(it->second)].type, p;
        // One of a block that is over is still there for the rest of the function.
        for (size_t i = f().locals.size(); i-- > 0;)
            if (f().locals[i].name == n) return p.kind = Place::Kind::Local, p.slot = int(i), p.type = f().locals[i].type, p;
        if (f().object >= 0) {
            const auto& members = p_.objects_[size_t(f().object)].members;
            for (size_t i = 0; i < members.size(); ++i)
                if (members[i].name == n) return p.kind = Place::Kind::Member, p.slot = int(i), p.type = members[i].type, p;
        }
        for (size_t i = 0; i < p_.globals_.size(); ++i)
            if (p_.globals_[i].name == n) return p.kind = Place::Kind::Global, p.slot = int(i), p.type = p_.globals_[i].type, p;
        return p;
    }

    Place known(const std::string& n) {
        if (n == "sys" && is(".")) {
            next();
            const std::string what = name();
            want("(");
            const int count = arguments();
            emit(Op::System, named(what), count);
            return {};
        }
        if (n == "self") return emit(Op::Self), Place();
        if (is("(")) {
            next();
            if (f().object >= 0) {
                for (int o = f().object; o >= 0; o = p_.objects_[size_t(o)].base) {
                    const auto& methods = p_.objects_[size_t(o)].methods;
                    if (const auto it = methods.find(n); it != methods.end()) {
                        const int count = arguments();
                        emit(Op::Own, it->second, count);
                        return {};
                    }
                }
            }
            if (const auto it = p_.functionOf_.find(n); it != p_.functionOf_.end()) {
                const int count = arguments();
                emit(Op::Function, it->second, count);
                return {};
            }
            if (f().object < 0) stop("no function " + n);
            emit(Op::Self);  // something that every entity can do
            const int count = arguments();
            emit(Op::Method, named(n), count);
            return {};
        }
        if (const Place p = variable(n); p.kind != Place::Kind::Value) return p;
        if (n.size() > 2 && n[n.size() - 2] == '_' && n.back() >= 'x' && n.back() <= 'z') {
            Place p = variable(n.substr(0, n.size() - 2));
            if (p.kind != Place::Kind::Value && p.type == Type::Vector) return p.part = n.back() - 'x', p.type = Type::Float, p;
        }
        if (const auto it = constantNames().find(n); it != constantNames().end()) return emit(Op::Push, constant(ScriptValue::of(it->second))), Place();
        // Channels of sounds go by their names here; the bits of what is solid to whom mean nothing.
        if (n.compare(0, 12, "SND_CHANNEL_") == 0) return emit(Op::Push, constant(ScriptValue::of(lowerName(n.substr(12))))), Place();
        if (n.compare(0, 9, "CONTENTS_") == 0) return emit(Op::Push, constant(ScriptValue::of(0.0))), Place();
        // What only the host understands comes to it by name.
        if (n.find('_') != std::string::npos && std::none_of(n.begin(), n.end(), [](char c) { return std::islower(uint8_t(c)); }))
            return emit(Op::Push, constant(ScriptValue::of(n))), Place();
        stop("unknown name " + n);
    }

    ScriptProgram& p_;
    std::vector<Token> t_;
    bool derives_ = false;
    size_t at_ = 0;
    std::vector<Body> bodies_;
    std::vector<std::pair<int, size_t>> first_;  // globals and where their values are
    std::map<std::string, int> nameOf_;
    int f_ = 0, loops_ = 0, depth_ = 0;
    std::vector<std::map<std::string, int>> scopes_;
    std::vector<std::pair<int, size_t>> breaks_, continues_;  // of which loop, and the jump
};

void ScriptProgram::read(std::string_view text, bool derives) {
    *this = ScriptProgram();
    hash_ = hashBytes(text.data(), text.size());
    ScriptReader(*this, text, derives).all();
}

int ScriptProgram::function(const std::string& name) const {
    const auto it = functionOf_.find(name);
    return it == functionOf_.end() || functions_[size_t(it->second)].code.empty() ? -1 : it->second;
}

int ScriptProgram::object(const std::string& name) const {
    for (size_t i = 0; i < objects_.size(); ++i)
        if (sameName(objects_[i].name, name)) return int(i);
    return -1;
}

int ScriptProgram::method(int object, const std::string& name) const {
    for (; object >= 0 && size_t(object) < objects_.size(); object = objects_[size_t(object)].base) {  // which comes before it
        const auto& methods = objects_[size_t(object)].methods;
        if (const auto it = methods.find(name); it != methods.end() && !functions_[size_t(it->second)].code.empty()) return it->second;
    }
    return -1;
}

bool ScriptProgram::is(int object, int base) const {
    while (object > base && size_t(object) < objects_.size()) object = objects_[size_t(object)].base;
    return object == base;
}

int ScriptProgram::overridden(int function, int object) const {
    const Function& f = functions_[size_t(function)];
    if (object == f.object || object < 0) return function;
    const size_t colons = f.name.rfind("::");
    const int m = colons == std::string::npos ? -1 : method(object, f.name.substr(colons + 2));
    return m < 0 ? function : m;
}

namespace {
constexpr size_t kMostIncludes = 32, kMostText = 4 << 20;

void include(std::string_view text, const std::function<std::string(const std::string&)>& read, std::set<std::string>& had, std::string& out) {
    for (size_t at = 0; at < text.size() && out.size() < kMostText;) {
        const size_t end = std::min(text.find('\n', at), text.size() - 1) + 1;
        const std::string_view line = text.substr(at, end - at);
        at = end;
        const size_t first = line.find_first_not_of(" \t");
        if (first == std::string_view::npos || line.compare(first, 8, "#include") != 0) {
            out += line;
            continue;
        }
        const size_t from = line.find('"'), to = from == std::string_view::npos ? from : line.find('"', from + 1);
        if (to != std::string_view::npos) {
            std::string path = lowerName(std::string(line.substr(from + 1, to - from - 1)));
            if (const size_t below = path.rfind("script/"); below != std::string::npos) path.erase(0, below);
            if (had.size() < kMostIncludes && had.insert(path).second) include(read(path), read, had, out);
        }
        out += '\n';
    }
}
}  // namespace

std::string withIncludes(std::string_view text, const std::function<std::string(const std::string& path)>& read) {
    std::string out;
    std::set<std::string> had;
    include(text, read, had, out);
    return out;
}

}  // namespace rage::game
