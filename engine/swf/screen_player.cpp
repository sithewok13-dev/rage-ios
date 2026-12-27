#include "engine/swf/screen_player.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace rage {
namespace {

constexpr int kDeepest = 24;       // sprites in sprites, functions in functions
constexpr int kLongest = 500000;   // operations of all scripts in one frame, and frames they jump over
constexpr int kMostNodes = 4096;
constexpr size_t kMostVertices = 1u << 20;
constexpr float kTextEdge = 2;     // pixels between a text field's bounds and its text

}  // namespace

// ---- What scripts work with -----------------------------------------------------------------

struct ScreenPlayer::Value {
    enum class Type : uint8_t { Undefined, Null, Bool, Number, Text, Object } type = Type::Undefined;
    double number = 0;
    std::string text;
    std::shared_ptr<Object> object;

    static Value of(double v) { Value r; r.type = Type::Number, r.number = v; return r; }
    static Value of(bool v) { Value r; r.type = Type::Bool, r.number = v; return r; }
    static Value of(std::string v) { Value r; r.type = Type::Text, r.text = std::move(v); return r; }
    static Value of(std::shared_ptr<Object> v) { Value r; if (v) r.type = Type::Object, r.object = std::move(v); return r; }

    double toNumber() const {
        if (type == Type::Text) {
            char* end = nullptr;
            const double v = std::strtod(text.c_str(), &end);
            return text.empty() || *end ? std::nan("") : v;
        }
        return type == Type::Number || type == Type::Bool ? number : type == Type::Null ? 0 : std::nan("");
    }
    bool truth() const {
        if (type == Type::Text) return !text.empty();
        return type == Type::Object || ((type == Type::Number || type == Type::Bool) && number != 0 && !std::isnan(number));
    }
    std::string toText() const {
        if (type == Type::Text) return text;
        if (type == Type::Bool) return number != 0 ? "true" : "false";
        if (type != Type::Number) return type == Type::Null ? "null" : type == Type::Object ? "[object]" : "undefined";
        char s[40];
        if (std::fabs(number) < 1e15 && number == std::floor(number)) std::snprintf(s, sizeof s, "%.0f", number);
        else std::snprintf(s, sizeof s, "%.15g", number);
        return s;
    }
    bool equals(const Value& o) const {
        const bool none = type == Type::Undefined || type == Type::Null, other = o.type == Type::Undefined || o.type == Type::Null;
        if (none || other) return none && other;
        if (type == Type::Object || o.type == Type::Object) return object == o.object;
        if (type == Type::Text && o.type == Type::Text) return text == o.text;
        return toNumber() == o.toNumber();
    }
};

struct ScreenPlayer::Object {
    virtual ~Object() = default;
    std::map<std::string, Value> members;
};

struct ScreenPlayer::Function : Object {
    std::shared_ptr<const ScreenScript> script;
    size_t begin = 0, end = 0;
    std::vector<std::pair<std::string, uint8_t>> parameters;  // with the register each goes to, or 0
    uint8_t registers = 0;
    uint16_t preload = 0;
    std::vector<std::string> pool;
    std::weak_ptr<Node> owner;  // of the timeline that it belongs to
};

// What a frame says about one depth.
struct ScreenPlayer::Slot {
    uint16_t character = 0, ratio = 0, clipDepth = 0;
    uint8_t blend = 0;
    ScreenMatrix matrix;
    ScreenColors colors;
    std::string name;
};

struct ScreenPlayer::Node : Object {
    explicit Node(std::shared_ptr<int> count) : alive(std::move(count)) { ++*alive; }
    ~Node() override { --*alive; }
    std::shared_ptr<int> alive;
    uint16_t character = 0;
    const ScreenTimeline* timeline = nullptr;  // sprites and the screen itself
    Node* parent = nullptr;
    Slot slot;
    std::map<uint16_t, Slot> slots;            // of the frame, by depth
    std::map<uint16_t, NodePtr> children;
    uint32_t frame = 0;
    bool playing = true, fresh = true;
    // From scripts.
    double xScale = std::nan(""), yScale = std::nan(""), alpha = 100;  // percent; those that are no number were left as placed
    bool visible = true, hasText = false;
    std::string text;

    NodePtr child(const std::string& name) const {
        for (const auto& [depth, c] : children)
            if (c->slot.name == name) return c;
        return nullptr;
    }
};

// ---- Scripts ----------------------------------------------------------------------------------
//
// The operations of the published format description that occur in the game's screens, and what they need.

class ScreenPlayer::Machine {
public:
    explicit Machine(ScreenPlayer& p) : p_(p) {}

    void run(const std::shared_ptr<const ScreenScript>& script, const NodePtr& self) {
        Frame f{script, self, {}, {}, {}, {}};
        f.registers.resize(4);
        execute(f, 0, script->size());
    }
    Value call(const std::shared_ptr<Function>& fn, const std::vector<Value>& arguments) {
        const NodePtr self = fn->owner.lock();
        if (!self || depth_ >= kDeepest) return {};
        Frame f{fn->script, self, fn->pool, {}, {}, {}};
        f.registers.resize(std::max<size_t>(fn->registers, 4));
        size_t at = 1;
        const auto give = [&](int bit, Value v) {
            if ((fn->preload >> bit & 1) && at < f.registers.size()) f.registers[at++] = std::move(v);
        };
        give(0, Value::of(std::static_pointer_cast<Object>(self)));  // this
        give(2, {}), give(4, {});                                    // arguments, super
        give(6, Value::of(std::static_pointer_cast<Object>(p_.root_)));
        give(7, self->parent ? Value::of(std::static_pointer_cast<Object>(share(self->parent))) : Value{});
        give(8, Value::of(p_.global_));
        for (size_t i = 0; i < fn->parameters.size(); ++i) {
            const auto& [name, to] = fn->parameters[i];
            const Value v = i < arguments.size() ? arguments[i] : Value{};
            if (to && to < f.registers.size()) f.registers[to] = v;
            else f.locals[name] = v;
        }
        ++depth_;
        execute(f, fn->begin, fn->end);
        --depth_;
        return f.result;
    }

private:
    struct Frame {
        std::shared_ptr<const ScreenScript> script;
        NodePtr self;
        std::vector<std::string> pool;
        std::vector<Value> registers, stack;
        std::map<std::string, Value> locals;
        Value result{};
    };

    // Nodes only live in shared pointers.
    NodePtr share(Node* n) const {
        if (n == p_.root_.get()) return p_.root_;
        if (!n || !n->parent) return nullptr;
        for (const auto& [depth, c] : n->parent->children)
            if (c.get() == n) return c;
        return nullptr;
    }

    static Value pop(Frame& f) {
        if (f.stack.empty()) return {};
        Value v = std::move(f.stack.back());
        f.stack.pop_back();
        return v;
    }
    static std::vector<Value> popArguments(Frame& f) {
        std::vector<Value> a;
        const double n = pop(f).toNumber();
        for (int i = 0; i < 16 && i < n; ++i) a.push_back(pop(f));
        return a;
    }

    Value variable(const Frame& f, const std::string& name) const {
        if (const auto it = f.locals.find(name); it != f.locals.end()) return it->second;
        if (name == "_global") return Value::of(p_.global_);
        if (name == "_root") return Value::of(std::static_pointer_cast<Object>(p_.root_));
        if (name == "this") return Value::of(std::static_pointer_cast<Object>(f.self));
        for (Object* o : {static_cast<Object*>(f.self.get()), static_cast<Object*>(p_.root_.get()), p_.global_.get()})
            if (const auto it = o->members.find(name); it != o->members.end()) return it->second;
        return Value::of(std::static_pointer_cast<Object>(f.self->child(name)));
    }

    Value member(const Value& of, const std::string& name) const {
        if (!of.object) return {};
        if (const Node* n = dynamic_cast<const Node*>(of.object.get())) {
            if (name == "_xscale") return Value::of(std::isnan(n->xScale) ? 100.0 * std::hypot(n->slot.matrix.a, n->slot.matrix.b) : n->xScale);
            if (name == "_yscale") return Value::of(std::isnan(n->yScale) ? 100.0 * std::hypot(n->slot.matrix.c, n->slot.matrix.d) : n->yScale);
            if (name == "_alpha") return Value::of(n->alpha);
            if (name == "_visible") return Value::of(n->visible);
            if (name == "_currentframe") return Value::of(double(n->frame + 1));
            if (name == "_parent") return Value::of(std::static_pointer_cast<Object>(share(n->parent)));
            if (name == "text") return Value::of(n->text);
            if (NodePtr c = n->child(name)) return Value::of(std::static_pointer_cast<Object>(c));
        }
        const auto it = of.object->members.find(name);
        return it == of.object->members.end() ? Value{} : it->second;
    }

    void setMember(const Value& of, const std::string& name, const Value& v) {
        if (!of.object) return;
        if (Node* n = dynamic_cast<Node*>(of.object.get())) {
            ++p_.version_;
            const double number = v.toNumber();
            if (name == "_visible") return void(n->visible = v.truth());
            if (name == "text") return void((n->text = v.toText(), n->hasText = true));
            for (const auto& [property, to] : {std::pair<const char*, double*>{"_xscale", &n->xScale}, {"_yscale", &n->yScale}, {"_alpha", &n->alpha}})
                if (name == property) return void(std::isfinite(number) ? *to = std::clamp(number, -1e4, 1e4) : 0);
        }
        if (of.object->members.size() < 256) of.object->members[name] = v;
    }

    // A label, or a number from 1 on.
    void go(const NodePtr& n, const Value& to, bool plays) {
        if (!n->timeline) return;
        n->playing = plays;
        uint32_t frame = kNone;
        if (to.type == Value::Type::Text)
            for (const ScreenTimeline::Label& l : n->timeline->labels)
                if (l.name == to.text) frame = l.frame;
        if (frame == kNone) {
            const double number = to.toNumber();
            if (!(number >= 1)) return;
            frame = uint32_t(std::min<double>(number, n->timeline->frames())) - 1;
        }
        p_.seek(*n, frame);
    }
    static constexpr uint32_t kNone = 0xffffffffu;

    Value callNamed(Frame& f, const std::string& name, const std::vector<Value>& a) {
        const Value v = variable(f, name);
        if (auto fn = std::dynamic_pointer_cast<Function>(v.object)) return call(fn, a);
        if (name == "round") return Value::of(a.empty() ? std::nan("") : std::floor(a[0].toNumber() + 0.5));
        if (name == "precacheSound") return a.empty() ? Value{} : a[0];
        if (name == "playSound" && !a.empty() && p_.sounds_.size() < 32) p_.sounds_.push_back(a[0].toText());
        if (name == "deactivate") p_.done_ = true;
        if ((name == "ReactivateUse" || name == "triggerTarget") && p_.requests_.size() < 32) p_.requests_.push_back(name);
        return {};
    }

    Value callMethod(Frame& f, const Value& on, const std::string& name, const std::vector<Value>& a) {
        const NodePtr n = std::dynamic_pointer_cast<Node>(on.object);
        if (n && (name == "gotoAndPlay" || name == "gotoAndStop")) return go(n, a.empty() ? Value{} : a[0], name == "gotoAndPlay"), Value{};
        if (n && name == "play") return n->playing = true, Value{};
        if (n && name == "stop") return n->playing = false, Value{};
        if (name.empty()) {
            if (auto fn = std::dynamic_pointer_cast<Function>(on.object)) return call(fn, a);
        } else if (auto fn = std::dynamic_pointer_cast<Function>(member(on, name).object)) {
            return call(fn, a);
        }
        (void)f;
        return {};
    }

    void execute(Frame& f, size_t at, size_t end) {
        const ScreenScript& s = *f.script;
        const std::shared_ptr<const ScreenScript> keep = f.script;
        end = std::min(end, s.size());
        const auto u16 = [&](size_t i) { return i + 2 <= end ? uint32_t(s[i]) | uint32_t(s[i + 1]) << 8 : 0u; };
        const auto word = [&](size_t& i, size_t stop) {
            std::string t;
            while (i < stop && s[i]) t += char(s[i++]);
            if (i < stop) ++i;
            return t;
        };
        while (at < end) {
            if (++p_.spent_ > kLongest) return;
            const uint8_t op = s[at++];
            const size_t length = op >= 0x80 ? u16(at) : 0;
            size_t i = op >= 0x80 ? at + 2 : at;
            if (i + length > end) return;
            at = i + length;
            const size_t stop = at;
            switch (op) {
            case 0x00: return;
            case 0x06: f.self->playing = true; break;
            case 0x07: f.self->playing = false; break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: {
                const double b = pop(f).toNumber(), a = pop(f).toNumber();
                f.stack.push_back(Value::of(op == 0x0a ? a + b : op == 0x0b ? a - b : op == 0x0c ? a * b : a / b));
                break;
            }
            case 0x0f: case 0x48: case 0x67: {
                const double b = pop(f).toNumber(), a = pop(f).toNumber();
                f.stack.push_back(Value::of(op == 0x67 ? a > b : a < b));
                break;
            }
            case 0x10: case 0x11: {
                const bool b = pop(f).truth(), a = pop(f).truth();
                f.stack.push_back(Value::of(op == 0x10 ? a && b : a || b));
                break;
            }
            case 0x12: f.stack.push_back(Value::of(!pop(f).truth())); break;
            case 0x17: pop(f); break;
            case 0x1c: f.stack.push_back(variable(f, pop(f).toText())); break;
            case 0x1d: {
                const Value v = pop(f);
                const std::string name = pop(f).toText();
                if (const auto it = f.locals.find(name); it != f.locals.end()) it->second = v;
                else if (f.self->members.size() < 256) f.self->members[name] = v;
                break;
            }
            case 0x30: {
                const double most = pop(f).toNumber();
                f.stack.push_back(Value::of(most >= 1 ? double(p_.random_() % uint32_t(std::min(most, 1e9))) : 0.0));
                break;
            }
            case 0x3c: {
                const Value v = pop(f);
                f.locals[pop(f).toText()] = v;
                break;
            }
            case 0x3d: {
                const std::string name = pop(f).toText();
                const std::vector<Value> a = popArguments(f);
                f.stack.push_back(callNamed(f, name, a));
                break;
            }
            case 0x3e: f.result = pop(f); return;
            case 0x47: {
                const Value b = pop(f), a = pop(f);
                if (a.type == Value::Type::Text || b.type == Value::Type::Text) f.stack.push_back(Value::of((a.toText() + b.toText()).substr(0, 4096)));
                else f.stack.push_back(Value::of(a.toNumber() + b.toNumber()));
                break;
            }
            case 0x0e: case 0x49: {
                const Value b = pop(f), a = pop(f);
                f.stack.push_back(Value::of(a.equals(b)));
                break;
            }
            case 0x4c: {
                const Value v = pop(f);
                f.stack.push_back(v), f.stack.push_back(v);
                break;
            }
            case 0x4e: {
                const std::string name = pop(f).toText();
                const Value of = pop(f);
                f.stack.push_back(member(of, name));
                break;
            }
            case 0x4f: {
                const Value v = pop(f);
                const std::string name = pop(f).toText();
                setMember(pop(f), name, v);
                break;
            }
            case 0x50: f.stack.push_back(Value::of(pop(f).toNumber() + 1)); break;
            case 0x51: f.stack.push_back(Value::of(pop(f).toNumber() - 1)); break;
            case 0x52: {
                const std::string name = pop(f).toText();
                const Value on = pop(f);
                const std::vector<Value> a = popArguments(f);
                f.stack.push_back(callMethod(f, on, name, a));
                break;
            }
            case 0x81: go(f.self, Value::of(double(u16(i)) + 1), false); break;  // a `play` follows
            case 0x87: if (i < stop && s[i] < f.registers.size() && !f.stack.empty()) f.registers[s[i]] = f.stack.back(); break;
            case 0x88: {
                const uint32_t n = u16(i);
                i += 2;
                f.pool.clear();
                for (uint32_t k = 0; k < n && i < stop; ++k) f.pool.push_back(word(i, stop)), ++p_.spent_;
                break;
            }
            case 0x8c: go(f.self, Value::of(word(i, stop)), false); break;
            case 0x96: push(f, i, stop); break;
            case 0x99: case 0x9d: {
                if (op == 0x9d && !pop(f).truth()) break;
                const int64_t to = int64_t(at) + int16_t(u16(i));
                if (to < 0 || to > int64_t(end)) return;
                at = size_t(to);
                break;
            }
            case 0x9f: {
                const bool plays = i < stop && (s[i] & 1);
                go(f.self, pop(f), plays);
                break;
            }
            case 0x8e: case 0x9b: {
                const std::string name = word(i, stop);
                auto fn = std::make_shared<Function>();
                const uint32_t n = u16(i);
                i += 2;
                if (op == 0x8e && i + 3 <= stop) fn->registers = s[i], fn->preload = uint16_t(u16(i + 1)), i += 3;
                for (uint32_t k = 0; k < n && i < stop; ++k) {
                    const uint8_t to = op == 0x8e ? s[i++] : uint8_t(0);
                    fn->parameters.push_back({word(i, stop), to});
                }
                p_.spent_ += int(f.pool.size());
                fn->script = f.script, fn->begin = at, fn->end = std::min(at + u16(i), end), fn->pool = f.pool, fn->owner = f.self;
                at = fn->end;
                const Value v = Value::of(std::static_pointer_cast<Object>(fn));
                if (name.empty()) f.stack.push_back(v);
                else if (f.self->members.size() < 256) f.self->members[name] = v;
                break;
            }
            default: return;  // a script that does more than this knows of
            }
            if (f.stack.size() > 1024) return;
        }
    }

    void push(Frame& f, size_t i, size_t stop) {
        const ScreenScript& s = *f.script;
        const auto little = [&](size_t n) {
            uint32_t v = 0;
            for (size_t k = 0; k < n; ++k, ++i) v |= i < stop ? uint32_t(s[i]) << (8 * k) : 0;
            return v;
        };
        while (i < stop) {
            const uint8_t type = s[i++];
            Value v;
            if (type == 0) {
                std::string t;
                while (i < stop && s[i]) t += char(s[i++]);
                ++i;
                v = Value::of(std::move(t));
            } else if (type == 1) {
                const uint32_t bits = little(4);
                float x;
                std::memcpy(&x, &bits, 4);
                v = Value::of(double(x));
            } else if (type == 2) {
                v.type = Value::Type::Null;
            } else if (type == 4) {
                const uint32_t r = little(1);
                if (r < f.registers.size()) v = f.registers[r];
            } else if (type == 5) {
                v = Value::of(little(1) != 0);
            } else if (type == 6) {  // the upper half comes first
                const uint64_t high = little(4), bits = high << 32 | little(4);
                double x;
                std::memcpy(&x, &bits, 8);
                v = Value::of(x);
            } else if (type == 7) {
                v = Value::of(double(int32_t(little(4))));
            } else if (type == 8 || type == 9) {
                const uint32_t k = little(type == 8 ? 1 : 2);
                if (k < f.pool.size()) v = Value::of(f.pool[k]);
            } else if (type != 3) {
                return;
            }
            f.stack.push_back(std::move(v));
        }
    }

    ScreenPlayer& p_;
    int depth_ = 0;
};

// ---- Timelines --------------------------------------------------------------------------------

ScreenPlayer::ScreenPlayer(std::shared_ptr<const ScreenFile> file, ScreenResources resources, uint32_t seed)
    : file_(std::move(file)), resources_(std::move(resources)), random_(seed ? seed : 1), global_(std::make_shared<Object>()) {
    root_ = std::make_shared<Node>(alive_);
    root_->timeline = &file_->main;
    if (!root_->timeline->frames()) return;
    apply(*root_, 0), reconcile(*root_);
    runScripts(root_, 0);
}

ScreenPlayer::~ScreenPlayer() = default;

ScreenPlayer::NodePtr ScreenPlayer::make(uint16_t character, Node* parent) {
    NodePtr n = std::make_shared<Node>(alive_);
    n->character = character, n->parent = parent;
    int deep = 0;
    for (const Node* p = parent; p; p = p->parent) ++deep;
    const ScreenCharacter* c = file_->find(character, ScreenCharacter::Kind::Sprite);
    if (!c || deep >= kDeepest || *alive_ > kMostNodes) return n;
    n->timeline = &file_->sprites[c->index];
    apply(*n, 0), reconcile(*n);
    return n;
}

// Puts what a frame changes into the slots.
void ScreenPlayer::apply(Node& node, uint32_t frame) {
    const ScreenTimeline& t = *node.timeline;
    for (uint32_t i = t.first[frame]; i < t.first[frame + 1]; ++i) {
        const ScreenStep& s = t.steps[i];
        if (s.kind == ScreenStep::Kind::Remove) node.slots.erase(uint16_t(s.index));
        if (s.kind != ScreenStep::Kind::Place) continue;
        const ScreenPlace& p = t.places[s.index];
        if (!p.move) node.slots[p.depth] = Slot();
        const auto it = node.slots.find(p.depth);
        if (it == node.slots.end()) continue;
        Slot& slot = it->second;
        if (p.hasCharacter) slot.character = p.character;
        if (p.hasMatrix) slot.matrix = p.matrix;
        if (p.hasColors) slot.colors = p.colors;
        if (p.hasRatio) slot.ratio = p.ratio;
        if (p.hasBlend) slot.blend = p.blend;
        if (p.clipDepth) slot.clipDepth = p.clipDepth;
        if (!p.name.empty()) slot.name = p.name;
    }
}

// Whatever is the same as before goes on where it was, the rest begins.
void ScreenPlayer::reconcile(Node& node) {
    ++version_;
    for (auto it = node.children.begin(); it != node.children.end();) {
        const auto s = node.slots.find(it->first);
        const bool stays = s != node.slots.end() && s->second.character == it->second->character && s->second.ratio == it->second->slot.ratio;
        it = stays ? std::next(it) : node.children.erase(it);
    }
    for (const auto& [depth, slot] : node.slots) {
        const auto known = node.children.find(depth);
        if (known == node.children.end() && *alive_ > 2 * kMostNodes) continue;
        NodePtr& c = known == node.children.end() ? node.children[depth] : known->second;
        if (!c) c = make(slot.character, &node);
        c->slot = slot;
    }
}

void ScreenPlayer::seek(Node& node, uint32_t frame) {
    if (!node.timeline || frame >= node.timeline->frames() || frame == node.frame || seeks_ >= 8 || spent_ > kLongest) return;
    const bool back = frame < node.frame;
    spent_ += int(back ? frame : frame - node.frame);
    if (back) node.slots.clear();
    for (uint32_t f = back ? 0 : node.frame + 1; f <= frame; ++f) apply(node, f);
    node.frame = frame;
    reconcile(node);
    NodePtr self = node.parent ? nullptr : root_;
    if (node.parent)
        for (const auto& [depth, c] : node.parent->children)
            if (c.get() == &node) self = c;
    ++seeks_;
    if (self) runScripts(self, frame);
    --seeks_;
}

void ScreenPlayer::runScripts(const NodePtr& node, uint32_t frame) {
    const ScreenTimeline& t = *node->timeline;
    for (uint32_t i = t.first[frame]; i < t.first[frame + 1]; ++i)
        if (t.steps[i].kind == ScreenStep::Kind::Script) Machine(*this).run(t.scripts[t.steps[i].index], node);
    std::vector<NodePtr> begun;
    for (const auto& [depth, c] : node->children)
        if (c->fresh && c->timeline) begun.push_back(c);
    for (const NodePtr& c : begun)
        if (c->fresh) c->fresh = false, runScripts(c, c->frame);
}

void ScreenPlayer::advance(const NodePtr& node) {
    std::vector<NodePtr> before;
    for (const auto& [depth, c] : node->children)
        if (c->timeline) before.push_back(c);
    if (const auto it = node->members.find("onEnterFrame"); it != node->members.end())
        if (auto fn = std::dynamic_pointer_cast<Function>(it->second.object)) Machine(*this).call(fn, {});
    if (node->playing && node->timeline->frames() > 1) {
        const uint32_t next = (node->frame + 1) % node->timeline->frames();
        if (next == 0) {
            seek(*node, 0);
        } else {
            node->frame = next;
            const ScreenTimeline& t = *node->timeline;
            if (t.first[next] != t.first[next + 1]) {
                apply(*node, next), reconcile(*node);
                runScripts(node, next);
            }
        }
    }
    for (const NodePtr& c : before) advance(c);
}

bool ScreenPlayer::step(float seconds) {
    const uint64_t before = version_;
    if (done_ || !root_->timeline->frames()) return false;
    time_ += clampf(seconds, 0, 0.25f) * file_->rate;
    for (; time_ >= 1 && !done_; time_ -= 1) spent_ = 0, advance(root_);
    return version_ != before;
}

bool ScreenPlayer::call(const std::string& name, const std::vector<double>& arguments) {
    const auto it = root_->members.find(name);
    const auto fn = it == root_->members.end() ? nullptr : std::dynamic_pointer_cast<Function>(it->second.object);
    if (!fn) return false;
    std::vector<Value> a;
    for (double d : arguments) a.push_back(Value::of(d));
    done_ = false, spent_ = 0;
    Machine(*this).call(fn, a);
    return true;
}

uint32_t ScreenPlayer::frame() const { return root_->frame; }

std::vector<std::string> ScreenPlayer::takeSounds() { return std::exchange(sounds_, {}); }
std::vector<std::string> ScreenPlayer::takeRequests() { return std::exchange(requests_, {}); }

// ---- Pictures ---------------------------------------------------------------------------------

void ScreenPlayer::draw(ScreenDrawing& out) const {
    out.clear();
    out.width = file_->width, out.height = file_->height;
    if (!done_) drawNode(out, *root_, {}, {}, 0, -1, false);
}

void ScreenPlayer::drawNode(ScreenDrawing& out, const Node& node, const ScreenMatrix& outer, const ScreenColors& tint, uint8_t blend, int mask, bool asMask) const {
    int inside = mask;
    uint16_t until = 0;
    for (const auto& entry : node.children) {
        const uint16_t depth = entry.first;
        const NodePtr& c = entry.second;
        if (depth > until) inside = mask;
        ScreenMatrix own = c->slot.matrix;
        const auto length = [](double percent, float& x, float& y) {
            const float l = std::hypot(x, y);
            if (!std::isnan(percent) && l > 1e-6f) x *= float(percent / 100) / l, y *= float(percent / 100) / l;
        };
        length(c->xScale, own.a, own.b), length(c->yScale, own.c, own.d);
        const ScreenMatrix m = outer * own;
        ScreenColors colors = tint * c->slot.colors;
        colors.times.w *= float(c->alpha / 100);
        const uint8_t how = c->slot.blend > 1 ? c->slot.blend : blend;
        const bool clips = c->slot.clipDepth != 0;
        const auto show = [&](bool masks) {
            if (!masks && (!c->visible || (colors.times.w <= 0 && colors.plus.w <= 0))) return;
            if (c->timeline) return drawNode(out, *c, m, colors, how, inside, masks);
            if (const ScreenCharacter* s = file_->find(c->character, ScreenCharacter::Kind::Shape)) return drawShape(out, file_->shapes[s->index], m, colors, how, inside, masks);
            const ScreenCharacter* s = file_->find(c->character, ScreenCharacter::Kind::Text);
            if (!s || masks) return;
            const ScreenText& t = file_->texts[s->index];
            drawText(out, t, c->hasText ? c->text : resources_.text ? resources_.text(t.text) : t.text, m, colors, how, inside);
        };
        if (!clips || asMask) {
            show(asMask);
            continue;
        }
        ScreenDrawing::Mask k;
        k.first = uint32_t(out.vertices.size()), k.outer = mask;
        inside = mask;
        show(true);
        k.count = uint32_t(out.vertices.size()) - k.first;
        out.masks.push_back(k);
        inside = int(out.masks.size()) - 1, until = c->slot.clipDepth;
    }
}

void ScreenPlayer::drawShape(ScreenDrawing& out, const ScreenShape& s, const ScreenMatrix& m, const ScreenColors& c, uint8_t blend, int mask, bool asMask) const {
    if (out.vertices.size() > kMostVertices) return;
    const auto begin = [&]() {
        ScreenRun r;
        r.first = uint32_t(out.vertices.size()), r.colors = c, r.blend = blend, r.mask = mask;
        return r;
    };
    const auto end = [&](ScreenRun& r) {
        r.count = uint32_t(out.vertices.size()) - r.first;
        if (r.count && !asMask) out.runs.push_back(std::move(r));
    };
    for (const ScreenFill& f : s.fills) {
        ScreenRun r = begin();
        r.color = f.color;
        if (f.bitmap >= 0) {
            const ScreenCharacter* b = file_->find(uint32_t(f.bitmap), ScreenCharacter::Kind::Bitmap);
            const ScreenMatrix all = m * f.toShape;
            const float det = all.a * all.d - all.b * all.c;
            if (!b || std::fabs(det) < 1e-9f) continue;
            const ScreenBitmap& bitmap = file_->bitmaps[b->index];
            r.source = ScreenRun::Source::Bitmap, r.repeats = f.repeats;
            r.x = bitmap.x, r.y = bitmap.y, r.width = bitmap.width, r.height = bitmap.height;
            r.color = bitmap.scale;
            ScreenMatrix& t = r.toTexel;
            t.a = all.d / det, t.b = -all.b / det, t.c = -all.c / det, t.d = all.a / det;
            t.tx = -(t.a * all.tx + t.c * all.ty), t.ty = -(t.b * all.tx + t.d * all.ty);
        }
        for (uint16_t i : f.indices) out.vertices.push_back(m.apply(f.vertices[i]));
        end(r);
    }
    for (const ScreenLine& l : s.lines) {
        ScreenRun r = begin();
        r.color = l.color;
        for (size_t i = 0; i + 2 < l.indices.size(); i += 3) {
            const Vec2 a = l.vertices[l.indices[i]], b = l.vertices[l.indices[i + 1]], d = b - a;
            const float n = length(d);
            if (!(n > 0)) continue;
            // As long as the corners stay closed.
            const Vec2 along = d * (l.width / 2 / n), side{-along.y, along.x};
            const Vec2 p[4] = {m.apply(a - along - side), m.apply(b + along - side), m.apply(b + along + side), m.apply(a - along + side)};
            for (int k : {0, 1, 2, 0, 2, 3}) out.vertices.push_back(p[k]);
        }
        end(r);
    }
}

void ScreenPlayer::drawText(ScreenDrawing& out, const ScreenText& t, const std::string& text, const ScreenMatrix& m, const ScreenColors& c, uint8_t blend, int mask) const {
    const ScreenCharacter* k = file_->find(t.font, ScreenCharacter::Kind::Font);
    const std::shared_ptr<const ScreenFont> font = k && resources_.font ? resources_.font(file_->fonts[k->index]) : nullptr;
    const float det = m.a * m.d - m.b * m.c;
    if (out.vertices.size() > kMostVertices || !font || font->alpha.empty() || std::fabs(det) < 1e-9f) return;
    const float scale = t.size / font->size, high = (font->above + font->below) * scale + t.leading;
    const float left = t.bounds.min.x + kTextEdge + t.left, right = t.bounds.max.x - kTextEdge - t.right;
    float y = t.bounds.min.y + kTextEdge + font->above * scale;
    for (size_t at = 0; at <= text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        float wide = 0;
        std::vector<const ScreenFont::Letter*> line;
        for (size_t i = at; i < end;) {
            const ScreenFont::Letter* l = font->find(nextCharacter(text, i));
            if (l) line.push_back(l), wide += float(l->advance) * scale;
        }
        float x = t.align == 1 ? right - wide : t.align == 2 ? (left + right - wide) / 2 : left + t.indent;
        for (const ScreenFont::Letter* l : line) {
            ScreenRun r;
            r.source = ScreenRun::Source::Letters, r.font = font;
            r.first = uint32_t(out.vertices.size()), r.count = 6;
            r.color = t.color, r.colors = c, r.blend = blend, r.mask = mask;
            r.x = l->x, r.y = l->y, r.width = l->width, r.height = l->height;
            const ScreenMatrix glyph = m * ScreenMatrix{scale, 0, 0, scale, x + float(l->left) * scale, y - float(l->top) * scale};
            const float gd = glyph.a * glyph.d - glyph.b * glyph.c;
            x += float(l->advance) * scale;
            if (!l->width || !l->height || std::fabs(gd) < 1e-9f) continue;
            ScreenMatrix& u = r.toTexel;
            u.a = glyph.d / gd, u.b = -glyph.b / gd, u.c = -glyph.c / gd, u.d = glyph.a / gd;
            u.tx = -(u.a * glyph.tx + u.c * glyph.ty), u.ty = -(u.b * glyph.tx + u.d * glyph.ty);
            const Vec2 p[4] = {glyph.apply({0, 0}), glyph.apply({float(l->width), 0}), glyph.apply({float(l->width), float(l->height)}), glyph.apply({0, float(l->height)})};
            for (int q : {0, 1, 2, 0, 2, 3}) out.vertices.push_back(p[q]);
            out.runs.push_back(std::move(r));
        }
        y += high;
        at = end + 1;
    }
}

}  // namespace rage
