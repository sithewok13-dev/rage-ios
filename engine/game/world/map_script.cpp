#include "engine/game/world/map_script.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

using Type = Event::Type;

constexpr uint64_t kReader = 1;           // changes whenever the same text would give other code
constexpr size_t kMaxText = 4u << 20;     // bytes of a script
constexpr int kMaxNesting = 100;
constexpr size_t kMaxThreads = 64, kMaxFrames = 32, kMaxStack = 512;
constexpr int kMaxSteps = 100000;         // instructions between two waits; more is a loop without end

enum Kind { Or, And, Equal, Unequal, Less, LessEqual, More, MoreEqual, Plus, Minus, Times, Over, kKinds };
struct Operator {
    const char* text;
    int rank;
};
constexpr Operator kOperators[kKinds] = {{"||", 1}, {"&&", 2}, {"==", 3}, {"!=", 3}, {"<", 4}, {"<=", 4}, {">", 4}, {">=", 4}, {"+", 5}, {"-", 5}, {"*", 6}, {"/", 6}};

const char* const kSystem[] = {"trigger", "wait", "waitframe", "random", "print", "println", "islayeractive"};
const char* const kMethods[] = {"remove", "hide", "show", "time", "acceltime", "deceltime", "rotateonce", "on", "off", "setsoundshader", "setlooping", "setnonlooping"};

template <size_t N>
bool known(const char* const (&list)[N], const std::string& name) {
    return std::any_of(std::begin(list), std::end(list), [&](const char* k) { return name == k; });
}

bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool digit(char c) { return c >= '0' && c <= '9'; }

struct Token {
    enum Is : uint8_t { End, Name, Number, Text, Sign } is = End;
    std::string text;  // names in lower case; "$" goes with the name
    double number = 0;
    int line = 1;
};

std::vector<Token> tokensOf(std::string_view s) {
    std::vector<Token> out;
    int line = 1;
    for (size_t i = 0; i < s.size();) {
        const char c = s[i];
        const auto next = [&](size_t n) { return i + n < s.size() ? s[i + n] : '\0'; };
        if (c == '\n') ++line;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++i;
        } else if (c == '/' && next(1) == '/') {
            while (i < s.size() && s[i] != '\n') ++i;
        } else if (c == '/' && next(1) == '*') {
            const size_t end = std::min(s.find("*/", i + 2), s.size());
            line += int(std::count(s.begin() + long(i), s.begin() + long(end), '\n'));
            i = std::min(end + 2, s.size());
        } else if (letter(c) || (c == '$' && (letter(next(1)) || digit(next(1))))) {
            const size_t from = i++;
            while (i < s.size() && (letter(s[i]) || digit(s[i]))) ++i;
            out.push_back({Token::Name, lowerName(s.substr(from, i - from)), 0, line});
        } else if (digit(c) || (c == '.' && digit(next(1)))) {
            const size_t from = i;
            while (i < s.size() && (digit(s[i]) || s[i] == '.')) ++i;
            double n = 0;
            parseDeclNumber(s.substr(from, i - from), n);
            out.push_back({Token::Number, {}, std::isfinite(n) ? n : 0, line});
        } else if (c == '"' || c == '\'') {
            const size_t end = std::min(s.find(c, i + 1), s.size());
            out.push_back({Token::Text, std::string(s.substr(i + 1, end - i - 1)), 0, line});
            line += int(std::count(s.begin() + long(i), s.begin() + long(end), '\n'));
            i = std::min(end + 1, s.size());
        } else {
            const std::string two = {c, next(1)};
            const bool both = std::any_of(std::begin(kOperators), std::end(kOperators), [&](const Operator& o) { return two == o.text; });
            out.push_back({Token::Sign, both ? two : std::string(1, c), 0, line});
            i += both ? 2 : 1;
        }
    }
    out.push_back({Token::End, {}, 0, line});
    return out;
}

bool isType(const std::string& s) {
    return s == "void" || s == "float" || s == "int" || s == "boolean" || s == "bool" || s == "entity" || s == "string" || s == "vector";
}

struct Wrong {
    std::string what;
};

}  // namespace

// Text to instructions, in two passes, since functions call others further down.
class MapScriptCompiler {
public:
    explicit MapScriptCompiler(MapScript& out) : out_(out) {}

    void run(std::string_view text) {
        tokens_ = tokensOf(text);
        for (const bool first : {true, false}) {
            at_ = 0;
            while (peek().is != Token::End) outside(first);
        }
    }

private:
    const Token& peek(size_t n = 0) const { return tokens_[std::min(at_ + n, tokens_.size() - 1)]; }
    bool sees(const char* sign, size_t n = 0) const { return peek(n).is == Token::Sign && peek(n).text == sign; }
    bool take(const char* sign) { return sees(sign) && (++at_, true); }
    void need(const char* sign) {
        if (!take(sign)) throw Wrong{std::string("no ") + sign};
    }
    std::string name() {
        if (peek().is != Token::Name || peek().text[0] == '$') throw Wrong{"no name"};
        return tokens_[at_++].text;
    }
    // To the end of the block or the statement.
    void skip() {
        for (int depth = 0; peek().is != Token::End; ++at_) {
            depth += sees("{") ? 1 : sees("}") ? -1 : 0;
            if (depth <= 0 && (sees("}") || sees(";"))) return void(++at_);
        }
    }

    void outside(bool first) {
        const size_t from = at_;
        const bool typed = peek().is == Token::Name && isType(peek().text) && peek(1).is == Token::Name;
        if (!typed) return skip();
        const std::string called = peek(1).text;
        if (!sees("(", 2)) {
            // float a = 1;
            if (first && shared_.size() < 1000) shared_.emplace(called, int(shared_.size())), out_.shared_ = int(shared_.size());
            return skip();  // guess: they start at 0; the scripts in question set them before they look
        }
        try {
            at_ += 3;
            MapScript::Function f;
            f.name = called;
            variables_.clear();
            while (!take(")")) {
                name();
                add(name());
                take(",");
            }
            f.parameters = int(variables_.size());
            if (take(";")) return;  // only said to exist
            if (first) {
                out_.byName_.emplace(f.name, int(out_.functions_.size()));
                out_.functions_.push_back(f);
                return skip();
            }
            const size_t before = out_.code_.size(), problems = out_.problems_.size();
            MapScript::Function& into = out_.functions_[size_t(out_.byName_.at(f.name))];
            if (into.end > into.begin) return skip();  // there twice
            try {
                into.begin = int(before);
                block(0);
                op(MapScript::Op::Number, number(0));
                op(MapScript::Op::Return);
                into.end = int(out_.code_.size());
                into.variables = int(variables_.size());
                into.parameters = f.parameters;
            } catch (const Wrong&) {
                out_.code_.resize(before), out_.problems_.resize(problems);
                into.begin = into.end = 0;
                throw;
            }
        } catch (const Wrong& w) {
            if (!first) out_.problems_.push_back("line " + std::to_string(peek().line) + ": " + called + " is left out: " + w.what);
            at_ = from;
            skip();
        }
    }

    int add(const std::string& variable) {
        if (variables_.size() >= 100) throw Wrong{"too many variables"};
        return variables_.emplace(variable, int(variables_.size())).first->second;
    }
    int op(MapScript::Op o, int a = 0, int b = 0) {
        out_.code_.push_back({o, a, b});
        return int(out_.code_.size()) - 1;
    }
    int number(double n) {
        out_.numbers_.push_back(n);
        return int(out_.numbers_.size()) - 1;
    }
    int text(const std::string& s) {
        out_.texts_.push_back(s);
        return int(out_.texts_.size()) - 1;
    }
    void here(int jump) { out_.code_[size_t(jump)].a = int(out_.code_.size()); }

    void block(int depth) {
        need("{");
        while (!take("}")) statement(depth + 1);
    }
    void statement(int depth) {
        if (depth > kMaxNesting) throw Wrong{"nested too deeply"};
        if (peek().is == Token::End) throw Wrong{"it does not end"};
        if (sees("{")) return block(depth);
        if (take(";")) return;
        const std::string word = peek().is == Token::Name ? peek().text : "";
        if (word == "if" || word == "while") {
            const int start = int(out_.code_.size());
            ++at_;
            need("("), expression(0, depth), need(")");
            const int past = op(MapScript::Op::JumpUnless);
            statement(depth + 1);
            if (word == "while") return op(MapScript::Op::Jump, start), here(past);
            if (peek().is != Token::Name || peek().text != "else") return here(past);
            ++at_;
            const int over = op(MapScript::Op::Jump);
            here(past);
            statement(depth + 1);
            return here(over);
        }
        if (word == "return") {
            ++at_;
            if (sees(";")) op(MapScript::Op::Number, number(0));
            else expression(0, depth);
            need(";");
            return void(op(MapScript::Op::Return));
        }
        if (word == "thread") {
            ++at_;
            const std::string f = name();
            const auto to = out_.byName_.find(f);
            if (to == out_.byName_.end()) throw Wrong{"thread " + f};
            need("(");
            op(MapScript::Op::Thread, to->second, arguments(depth, to->second));
            return need(";");
        }
        if (isType(word) && peek(1).is == Token::Name) {
            ++at_;
            const int v = add(name());
            if (take("=")) expression(0, depth);
            else op(MapScript::Op::Number, number(0));
            op(MapScript::Op::Store, v), op(MapScript::Op::Pop);
            return need(";");
        }
        if (!word.empty() && sees("=", 1)) {
            at_ += 2;
            expression(0, depth);
            if (const auto v = variables_.find(word); v != variables_.end()) op(MapScript::Op::Store, v->second);
            else if (const auto s = shared_.find(word); s != shared_.end()) op(MapScript::Op::StoreShared, s->second);
            else throw Wrong{"no variable " + word};
            op(MapScript::Op::Pop);
            return need(";");
        }
        expression(0, depth);
        op(MapScript::Op::Pop);
        need(";");
    }

    // After the "(". `function` is one of the script, or -1.
    int arguments(int depth, int function) {
        int n = 0;
        while (!take(")")) {
            if (n) need(",");
            expression(0, depth + 1);
            if (++n > 16) throw Wrong{"too many arguments"};
        }
        if (function >= 0 && n != out_.functions_[size_t(function)].parameters) throw Wrong{"a call with other arguments"};
        return n;
    }

    void expression(int rank, int depth) {
        if (depth > kMaxNesting) throw Wrong{"nested too deeply"};
        value(depth);
        for (;;) {
            int kind = 0;
            while (kind < kKinds && !sees(kOperators[kind].text)) ++kind;
            if (kind == kKinds || kOperators[kind].rank <= rank) return;
            ++at_;
            expression(kOperators[kind].rank, depth + 1);
            op(MapScript::Op::Binary, kind);
        }
    }
    void value(int depth) {
        if (depth > kMaxNesting) throw Wrong{"nested too deeply"};
        if (take("(")) {
            expression(0, depth + 1), need(")");
        } else if (take("!")) {
            return value(depth + 1), void(op(MapScript::Op::Not));
        } else if (take("-")) {
            return value(depth + 1), void(op(MapScript::Op::Negate));
        } else if (take("@")) {
            // @sound( "name" ): the name is all there is to it.
            name(), need("("), value(depth + 1), need(")");
        } else if (peek().is == Token::Number) {
            op(MapScript::Op::Number, number(tokens_[at_++].number));
        } else if (peek().is == Token::Text) {
            op(MapScript::Op::Text, text(tokens_[at_++].text));
        } else if (peek().is == Token::Name) {
            const int line = peek().line;
            const std::string word = tokens_[at_++].text;
            if (word[0] == '$') {
                op(MapScript::Op::Thing, text(word.substr(1)));
            } else if (word == "sys" && take(".")) {
                call(MapScript::Op::System, line, depth);
                return;
            } else if (word == "true" || word == "false") {
                op(MapScript::Op::Number, number(word == "true"));
            } else if (take("(")) {
                const int f = out_.find(word);
                if (f < 0) throw Wrong{"no function " + word};
                op(MapScript::Op::Call, f, arguments(depth, f));
            } else if (const auto v = variables_.find(word); v != variables_.end()) {
                op(MapScript::Op::Load, v->second);
            } else if (const auto s = shared_.find(word); s != shared_.end()) {
                op(MapScript::Op::LoadShared, s->second);
            } else {
                throw Wrong{"no variable " + word};
            }
        } else {
            throw Wrong{"something unknown"};
        }
        while (sees(".")) call(MapScript::Op::Method, tokens_[at_++].line, depth);
    }
    void call(MapScript::Op o, int line, int depth) {
        const std::string what = name();
        need("(");
        const int n = arguments(depth, -1);
        if (!(o == MapScript::Op::System ? known(kSystem, what) : known(kMethods, what))) out_.problems_.push_back("line " + std::to_string(line) + ": " + what + " does nothing here");
        op(o, text(what), n);
    }

    MapScript& out_;
    std::vector<Token> tokens_;
    size_t at_ = 0;
    std::unordered_map<std::string, int> variables_, shared_;
};

std::shared_ptr<const MapScript> MapScript::parse(std::string_view text) {
    auto out = std::make_shared<MapScript>();
    out->hash_ = hashBytes(text.data(), text.size(), hashBytes(&kReader, sizeof kReader));
    if (text.size() > kMaxText) out->problems_.push_back("the script is too long");
    else MapScriptCompiler(*out).run(text);
    return out;
}

int MapScript::find(std::string_view function) const {
    const auto it = byName_.find(lowerName(function));
    return it == byName_.end() ? -1 : it->second;
}

std::vector<std::string> MapScript::functions() const {
    std::vector<std::string> out;
    for (const Function& f : functions_)
        if (f.end > f.begin) out.push_back(f.name);
    return out;
}

// Goes with the idWorldspawn, the one entity that every map has, always.
class MapScriptHost : public EntityLogic {
public:
    explicit MapScriptHost(std::shared_ptr<const MapScript> script) : script_(std::move(script)), shared_(size_t(script_->shared_)) {}

    void begin(World& world, Entity& self, const std::string& function, EntityId entity, EntityId activator) {
        const int f = script_->find(function);
        if (f < 0) return;
        std::vector<Value> with;
        for (const EntityId id : {entity, activator}) with.push_back(Value{Value::Thing, 0, {}, id});
        with.resize(size_t(script_->functions_[size_t(f)].parameters));
        begin(world, self, f, std::move(with));
    }

private:
    struct Value {
        enum Is : uint8_t { Number, Text, Thing } is = Number;
        double number = 0;
        std::string text = {};
        EntityId thing = kNoEntity;
        bool yes() const { return is == Number ? number != 0 : is == Text ? !text.empty() : thing != kNoEntity; }
    };
    struct Frame {
        int function = 0, at = 0, variables = 0;  // where they begin on the stack
    };
    struct Thread {
        int id = 0;
        std::vector<Frame> frames;
        std::vector<Value> stack;
    };

    void start(World& world, Entity& self) override {
        // A saved game goes on where it was, with what main() left.
        if (!world.resuming()) begin(world, self, "main", kNoEntity, kNoEntity);
    }
    void timer(World& world, Entity& self, int id, EntityId) override {
        for (size_t i = 0; i < threads_.size(); ++i) {
            if (threads_[i].id != id) continue;
            Thread t = std::move(threads_[i]);
            threads_.erase(threads_.begin() + long(i));
            return go(world, self, std::move(t));
        }
    }

    void begin(World& world, Entity& self, int f, std::vector<Value> with) {
        if (script_->functions_[size_t(f)].end == 0) return;
        Thread t;
        if (enter(t, f, std::move(with))) go(world, self, std::move(t));
    }
    bool enter(Thread& t, int f, std::vector<Value> with) {
        const MapScript::Function& to = script_->functions_[size_t(f)];
        if (t.frames.size() >= kMaxFrames || t.stack.size() + size_t(to.variables) > kMaxStack) return false;
        t.frames.push_back({f, to.begin, int(t.stack.size())});
        with.resize(size_t(to.variables));
        t.stack.insert(t.stack.end(), with.begin(), with.end());
        return true;
    }

    // Until it waits or is done. A thread that does what cannot be right just ends.
    void go(World& world, Entity& self, Thread t) {
        using Op = MapScript::Op;
        for (int steps = 0; steps < kMaxSteps && !t.frames.empty() && t.stack.size() < kMaxStack; ++steps) {
            Frame& frame = t.frames.back();
            const MapScript::Instruction in = script_->code_[size_t(frame.at++)];
            const auto push = [&](Value v) { t.stack.push_back(std::move(v)); };
            const auto variable = [&](int v) -> Value& { return t.stack[size_t(frame.variables + v)]; };
            const auto pop = [&] {
                Value v = std::move(t.stack.back());
                t.stack.pop_back();
                return v;
            };
            const size_t holds = size_t(frame.variables + script_->functions_[size_t(frame.function)].variables);
            const size_t takes = in.op == Op::Binary ? 2 : in.op == Op::Method ? size_t(in.b) + 1 : in.op == Op::System || in.op == Op::Call || in.op == Op::Thread ? size_t(in.b)
                                 : in.op == Op::Number || in.op == Op::Text || in.op == Op::Thing || in.op == Op::Load || in.op == Op::LoadShared || in.op == Op::Jump ? 0 : 1;
            if (t.stack.size() < holds + takes) return;  // only a damaged save gets here
            switch (in.op) {
                case Op::Number: push(numberOf(script_->numbers_[size_t(in.a)])); break;
                case Op::Text: push(Value{Value::Text, 0, script_->texts_[size_t(in.a)], kNoEntity}); break;
                case Op::Thing: {
                    const Entity* e = world.find(script_->texts_[size_t(in.a)]);
                    push(Value{Value::Thing, 0, {}, e ? e->id : kNoEntity});
                    break;
                }
                case Op::Load: push(Value(variable(in.a))); break;
                case Op::Store: variable(in.a) = t.stack.back(); break;
                case Op::LoadShared: push(numberOf(shared_[size_t(in.a)])); break;
                case Op::StoreShared: shared_[size_t(in.a)] = t.stack.back().number; break;
                case Op::Binary: {
                    const Value b = pop(), a = pop();
                    push(numberOf(binary(in.a, a, b)));
                    break;
                }
                case Op::Not: push(numberOf(!pop().yes())); break;
                case Op::Negate: push(numberOf(-pop().number)); break;
                case Op::Pop: pop(); break;
                case Op::Jump: frame.at = in.a; break;
                case Op::JumpUnless:
                    if (!pop().yes()) frame.at = in.a;
                    break;
                case Op::Call:
                case Op::Thread: {
                    std::vector<Value> with(std::make_move_iterator(t.stack.end() - in.b), std::make_move_iterator(t.stack.end()));
                    t.stack.resize(t.stack.size() - size_t(in.b));
                    if (in.op == Op::Thread) {
                        if (++started_ < 1000) begin(world, self, in.a, std::move(with));
                        --started_;
                    } else if (script_->functions_[size_t(in.a)].end == 0) {
                        push(numberOf(0));  // one that could not be read
                    } else if (!enter(t, in.a, std::move(with))) {
                        return;
                    }
                    break;
                }
                case Op::System:
                case Op::Method: {
                    std::vector<Value> with(std::make_move_iterator(t.stack.end() - in.b), std::make_move_iterator(t.stack.end()));
                    t.stack.resize(t.stack.size() - size_t(in.b));
                    with.resize(std::max<size_t>(with.size(), 2));
                    const std::string& what = script_->texts_[size_t(in.a)];
                    if (in.op == Op::Method) {
                        const Value on = pop();
                        push(numberOf(0));
                        if (what == "setsoundshader") music(world, self, on.thing, with[0].text);
                        else if (Entity* e = world.get(on.thing); e && e->active) method(world, *e, what, with);
                    } else if (what == "random") {
                        push(numberOf(world.random(0, float(with[0].number))));
                    } else if (what == "islayeractive") {
                        push(numberOf(world.layerOn(with[0].text) ? 1 : 0));
                    } else {
                        push(numberOf(0));
                        if (what == "trigger") world.activate(with[0].thing, with[1].thing);
                        if (what == "wait" || what == "waitframe") {
                            if (threads_.size() >= kMaxThreads) return;
                            t.id = next_ = next_ % 1000000 + 1;
                            world.after(self, what == "wait" ? clampf(float(with[0].number), 0, 1e6f) : 0, t.id, kNoEntity);
                            threads_.push_back(std::move(t));
                            return;
                        }
                    }
                    break;
                }
                case Op::Return: {
                    Value v = pop();
                    t.stack.resize(size_t(frame.variables));
                    t.frames.pop_back();
                    t.stack.push_back(std::move(v));
                    break;
                }
            }
        }
    }

    static Value numberOf(double n) { return Value{Value::Number, std::isfinite(n) ? n : 0, {}, kNoEntity}; }
    static double binary(int kind, const Value& a, const Value& b) {
        const bool same = a.is == b.is && (a.is == Value::Number ? a.number == b.number : a.is == Value::Text ? a.text == b.text : a.thing == b.thing);
        switch (kind) {
            case Or: return a.yes() || b.yes();
            case And: return a.yes() && b.yes();
            case Equal: return same;
            case Unequal: return !same;
            case Less: return a.number < b.number;
            case LessEqual: return a.number <= b.number;
            case More: return a.number > b.number;
            case MoreEqual: return a.number >= b.number;
            case Plus: return a.number + b.number;
            case Minus: return a.number - b.number;
            case Times: return a.number * b.number;
            case Over: return b.number != 0 ? a.number / b.number : 0;
        }
        return 0;
    }

    // The scripts keep the music of the level in a loudspeaker. The game plays that by itself, when it hears of the
    // functions that switch it, so it is told in the same way.
    static void music(World& world, const Entity& self, EntityId speaker, const std::string& name) {
        const char* const levels[] = {"/level_one", "/level_two", "/level_three"};
        for (int i = 0; i < 3; ++i) {
            const std::string end = levels[i];
            if (name.size() < end.size() || name.compare(name.size() - end.size(), end.size(), end) != 0) continue;
            world.emit(Type::ScriptCall, self.id, kNoEntity, "music_level_" + std::to_string(i + 1));
            world.remove(speaker);
        }
    }
    void method(World& world, Entity& e, const std::string& what, const std::vector<Value>& with) {
        const float n = clampf(float(with[0].number), 0, 1e6f);
        if (what == "remove") return world.remove(e.id);
        if (what == "hide" || what == "show") return world.setHidden(e.id, what == "hide");
        MoverLogic* const m = moverOf(&e);
        if (!m) return;
        std::array<float, 3>& t = times_[e.name];  // seconds in all, speeding up, slowing down
        if (what == "time") t[0] = n;
        if (what == "acceltime") t[1] = n;
        if (what == "deceltime") t[2] = n;
        if (what == "rotateonce") {
            double turn[3] = {};
            size_t at = 0;
            for (double& d : turn) {
                at = std::min(with[0].text.find_first_not_of(' ', at), with[0].text.size());
                const size_t end = std::min(with[0].text.find(' ', at), with[0].text.size());
                if (!parseDeclNumber(std::string_view(with[0].text).substr(at, end - at), d) || !std::isfinite(d)) d = 0;
                at = end;
            }
            m->setTimes(t[0], t[1], t[2]);
            m->rotateBy(world, e, float(turn[0]), float(turn[1]), float(turn[2]));
        }
    }

    void state(StateIo& io) override {
        // In a box of its own, so that a save made with another version of the script only loses what it was doing.
        std::vector<uint8_t> box;
        if (!io.reading()) {
            StateIo inner;
            contents(inner);
            box = std::move(inner.bytes());
        }
        io.io(box);
        if (!io.reading() || io.failed()) return;
        StateIo inner(box);
        MapScriptHost read(script_);
        read.contents(inner);
        if (inner.failed() || inner.left()) return;
        shared_ = read.shared_, next_ = read.next_, threads_ = read.threads_, times_ = read.times_;
    }
    void contents(StateIo& io) {
        uint64_t script = script_->hash_;
        io.io(script);
        if (script != script_->hash_) return io.fail();
        for (double& d : shared_) io.io(d);
        io.io(next_);
        io.map(times_, [&](std::array<float, 3>& t) { for (float& f : t) io.io(f); });
        if (next_ < 0 || next_ > 1000000) io.fail();
        threads_.resize(io.count(threads_.size(), 12));
        if (threads_.size() > kMaxThreads) return io.fail();
        for (Thread& t : threads_) {
            io.io(t.id);
            t.stack.resize(io.count(t.stack.size(), 17));
            if (t.stack.size() > kMaxStack) return io.fail();
            for (Value& v : t.stack) io.enumeration(v.is, Value::Thing), io.io(v.number), io.io(v.text), io.io(v.thing);
            t.frames.resize(io.count(t.frames.size(), 12));
            if (t.frames.size() > kMaxFrames) return io.fail();
            int least = 0;
            for (Frame& f : t.frames) {
                io.io(f.function), io.io(f.at), io.io(f.variables);
                if (!io.reading()) continue;
                if (io.failed() || f.function < 0 || size_t(f.function) >= script_->functions_.size()) return io.fail();
                const MapScript::Function& of = script_->functions_[size_t(f.function)];
                if (f.at < of.begin || f.at >= of.end || f.variables < least || size_t(f.variables + of.variables) > t.stack.size()) return io.fail();
                least = f.variables + of.variables;
            }
        }
    }

    std::shared_ptr<const MapScript> script_;
    std::vector<double> shared_;
    int next_ = 0, started_ = 0;
    std::vector<Thread> threads_;                  // all of them wait
    std::map<std::string, std::array<float, 3>> times_;
};

namespace {
// For an entity that names a function.
class CallLogic : public EntityLogic {
    void called(World& world, Entity& self, EntityId activator) override {
        for (const Entity& e : world.entities()) {
            if (e.className != "idWorldspawn") continue;
            Entity* w = world.get(e.id);
            if (auto* host = w->active ? dynamic_cast<MapScriptHost*>(w->logic.get()) : nullptr) host->begin(world, *w, self.fields.text("call"), self.id, activator);
            return;
        }
    }
};
}  // namespace

void installMapScript(World& world, std::shared_ptr<const MapScript> script) {
    for (const std::string& f : script->functions()) world.registerScript(f, [] { return std::make_unique<CallLogic>(); });
    world.registerClass("idWorldspawn", [script] { return std::make_unique<MapScriptHost>(script); });
}

bool runsMapScript(std::string_view map) {
    const size_t slash = map.rfind('/');
    return lowerName(map.substr(slash == std::string_view::npos ? 0 : slash + 1)).compare(0, 12, "sewer_level_") == 0;
}

}  // namespace rage::game
