#include "engine/game/world/fields.h"

#include <algorithm>

#include "engine/formats/level.h"

namespace rage::game {
namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

// The n of `item[n]`, or -1.
long itemIndex(std::string_view key) {
    if (key.size() < 7 || key.size() > 14 || key.substr(0, 5) != "item[" || key.back() != ']') return -1;
    long n = 0;
    for (char c : key.substr(5, key.size() - 6)) {
        if (c < '0' || c > '9') return -1;
        n = n * 10 + (c - '0');
    }
    return n;
}

void convert(const DeclNode& node, Field& out) {
    size_t equals = 0;
    while (equals < node.tokens.size() &&
           !(node.tokens[equals].kind == DeclToken::Kind::Symbol && node.tokens[equals].text == "="))
        ++equals;
    size_t value;
    if (equals < node.tokens.size() && equals > 0) {
        out.key = std::string(node.tokens[equals - 1].text);
        for (size_t i = 0; i + 1 < equals; ++i) out.type += node.tokens[i].text;
        value = equals + 1;
    } else {  // `key value`, as in the decls written line by line
        if (!node.tokens.empty()) out.key = std::string(node.tokens[0].text);
        value = 1;
    }
    if (value < node.tokens.size() && node.hasBlock && node.tokens[value].text == "!") {
        out.replaces = true;
        ++value;
    }
    for (size_t i = value; i < node.tokens.size(); ++i) {
        if (i > value) out.value += ' ';
        out.value += node.tokens[i].text;
        out.quoted |= node.tokens[i].kind == DeclToken::Kind::String;
    }
    out.block = node.hasBlock;
    out.children.resize(node.children.size());
    for (size_t i = 0; i < node.children.size(); ++i) convert(node.children[i], out.children[i]);
}

}  // namespace

bool sameName(std::string_view a, std::string_view b) {
    return a.size() == b.size() && (a.empty() || lower(a[0]) == lower(b[0])) &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

size_t NameHash::operator()(std::string_view s) const {
    uint64_t h = 1469598103934665603u;
    for (const char c : s) h = (h ^ uint8_t(lower(c))) * 1099511628211u;
    return size_t(h ^ (h >> 32));
}

std::string lowerName(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = lower(c);
    return out;
}

const Field* Field::child(std::string_view name) const {
    for (const Field& f : children)
        if (sameName(f.key, name)) return &f;
    return nullptr;
}

Field* Field::child(std::string_view name) {
    return const_cast<Field*>(static_cast<const Field*>(this)->child(name));
}

const Field* Field::find(std::string_view path) const {
    const Field* f = this;
    while (f && !path.empty()) {
        const size_t dot = path.find('.');
        f = f->child(path.substr(0, dot));
        path = dot == std::string_view::npos ? std::string_view() : path.substr(dot + 1);
    }
    return f;
}

std::string Field::text(std::string_view path, std::string_view fallback) const {
    const Field* f = find(path);
    if (!f || f->block) return std::string(fallback);
    return f->value == "NULL" ? std::string() : f->value;
}

double Field::number(std::string_view path, double fallback) const {
    const Field* f = find(path);
    double v;
    return f && !f->block && parseDeclNumber(f->value, v) ? v : fallback;
}

bool Field::boolean(std::string_view path, bool fallback) const {
    const Field* f = find(path);
    if (!f || f->block) return fallback;
    if (sameName(f->value, "true")) return true;
    if (sameName(f->value, "false")) return false;
    double v;
    return parseDeclNumber(f->value, v) ? v != 0 : fallback;
}

Vec3 Field::vector(std::string_view path, Vec3 fallback) const {
    const Field* f = find(path);
    if (!f) return fallback;
    return {float(f->number("x", fallback.x)), float(f->number("y", fallback.y)), float(f->number("z", fallback.z))};
}

std::vector<const Field*> Field::list(std::string_view path) const {
    std::vector<const Field*> out;
    const Field* f = find(path);
    if (!f) return out;
    std::vector<std::pair<long, const Field*>> items;
    for (const Field& c : f->children)
        if (const long i = itemIndex(c.key); i >= 0) items.emplace_back(i, &c);
    std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.first < b.first; });
    const bool counted = f->child("num") != nullptr;
    const double num = f->number("num");
    long next = 0;
    for (auto& [i, item] : items) {
        if (i < next) continue;  // written twice
        if (counted ? double(i) >= num : i != next) break;
        out.push_back(item);
        next = i + 1;
    }
    return out;
}

std::vector<std::string> Field::names(std::string_view path) const {
    std::vector<std::string> out;
    for (const Field* f : list(path))
        if (std::string s = f->text(""); !s.empty()) out.push_back(std::move(s));
    return out;
}

Field fieldsFrom(const DeclNode* node) {
    Field out;
    out.block = true;
    if (!node) return out;
    out.children.resize(node->children.size());
    for (size_t i = 0; i < node->children.size(); ++i) convert(node->children[i], out.children[i]);
    return out;
}

void inheritFields(Field& base, const Field& over) {
    if (!over.type.empty()) base.type = over.type;
    if (over.replaces || !over.block || !base.block) {
        std::string type = std::move(base.type), key = std::move(base.key);
        base = over;
        base.type = std::move(type);
        if (!key.empty()) base.key = std::move(key);
        return;
    }
    for (const Field& f : over.children) {
        if (Field* old = base.child(f.key))
            inheritFields(*old, f);
        else
            base.children.push_back(f);
    }
    if (over.child("num")) {
        const double num = over.number("num");
        base.children.erase(std::remove_if(base.children.begin(), base.children.end(),
                                           [&](const Field& f) { return double(itemIndex(f.key)) >= num && itemIndex(f.key) >= 0; }),
                            base.children.end());
    }
}

}  // namespace rage::game
