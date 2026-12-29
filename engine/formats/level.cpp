#include "level.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rage {
namespace {

std::string leafName(const std::string& map) {
    const size_t slash = map.rfind('/');
    return slash == std::string::npos ? map : map.substr(slash + 1);
}

bool failText(std::string& error, const char* what, const DeclLexer& lex, const DeclToken& t) {
    error = std::string(what) + " at line " + std::to_string(lex.lineAt(t.offset));
    return false;
}

bool isSymbol(const DeclToken& t, char c) { return t.kind == DeclToken::Kind::Symbol && t.text[0] == c; }

bool toFloat(std::string_view s, float& out) {
    double v;
    if (!parseDeclNumber(s, v) || !(std::fabs(v) < 1e30)) return false;
    out = float(v);
    return true;
}

// Components that are not written keep their default.
void readVec(const DeclNode* n, std::array<float, 3>& v, const char* names = "xyz") {
    for (size_t i = 0; i < 3; ++i) toFloat(entityValue(n, {names + i, 1}), v[i]);
}

std::string text(const DeclNode* n, std::string_view name) { return std::string(entityValue(n, name)); }

LevelEntity toEntity(const DeclNode& def, const DeclNode* layers) {
    LevelEntity e;
    e.name = std::string(def.value());
    e.className = text(&def, "class");
    e.inherit = text(&def, "inherit");
    if (layers)
        for (const DeclNode& l : layers->children)
            for (const DeclToken& t : l.tokens) e.layers.emplace_back(t.text);
    const DeclNode* edit = entityField(&def, "edit");
    readVec(entityField(edit, "spawnPosition"), e.position);
    if (entityField(edit, "megaModelSpawnPosition")) e.position[0] = e.position[1] = e.position[2] = 0;  // drawn and solid where it was modelled
    const DeclNode* mat = entityField(entityField(edit, "spawnOrientation"), "mat");
    readVec(entityField(mat, "mat[0]"), e.axis[0]);
    readVec(entityField(mat, "mat[1]"), e.axis[1]);
    readVec(entityField(mat, "mat[2]"), e.axis[2]);
    const DeclNode* render = entityField(edit, "renderModelInfo");
    e.renderModel = text(render, "model");
    if (e.renderModel == "NULL") e.renderModel.clear();
    // The model of these is only the frame, or one that the game does not have; the leaf is named beside it.
    if (e.className == "idDoor_Parametric")
        if (std::string leaf = text(edit, "door"); !leaf.empty() && leaf != "NULL") e.renderModel = std::move(leaf);
    e.customMaterial = text(render, "customMaterial");
    readVec(entityField(render, "scale"), e.scale);
    readVec(entityField(render, "color"), e.color, "rgb");
    toFloat(entityValue(entityField(render, "color"), "a"), e.strength);
    const DeclNode* clip = entityField(edit, "clipModelInfo");
    e.clipType = text(clip, "type");
    e.clipModel = text(clip, "clipModelName");
    e.bindParent = text(entityField(edit, "bindInfo"), "bindParent");
    e.hidden = entityValue(entityField(edit, "flags"), "hide") == "true";
    return e;
}

// ---- Big-endian binary.
struct Reader {
    const uint8_t* d;
    size_t left;
    bool ok = true;
    const uint8_t* take(size_t n) {
        if (!ok || n > left) {
            ok = false;
            return nullptr;
        }
        const uint8_t* r = d;
        d += n;
        left -= n;
        return r;
    }
    uint32_t u32() {
        const uint8_t* p = take(4);
        return p ? uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3] : 0;
    }
};

}  // namespace

std::string entitiesPath(const std::string& map) { return "maps/" + map + ".entities"; }
std::string ambientPath(const std::string& map) { return "maps/" + map + ".ambient"; }
std::string procPath(const std::string& map) { return "maps/" + map + "/_combo/" + leafName(map) + ".proc"; }
std::string areaModelPath(const std::string& map, int area) {
    return "maps/" + map + "/_combo/_area" + std::to_string(area) + ".bmodel";
}
std::string skyModelPath(const std::string& map) { return "maps/" + map + "/_combo/sky.bmodel"; }
std::string worldCollisionPath(const std::string& map) { return "maps/" + map + "/_combo/world.bcm"; }
std::string worldCollisionStreamPath(const std::string& map) { return "maps/" + map + "/_combo/world.tbcm"; }
std::string mapResourcesPath(const std::string& map) { return "generated/buildgame/" + map + ".mapresources"; }

const DeclNode* entityField(const DeclNode* parent, std::string_view name) {
    if (!parent) return nullptr;
    for (const DeclNode& c : parent->children)
        for (size_t i = 0; i < c.tokens.size(); ++i)
            if (i + 1 < c.tokens.size() && isSymbol(c.tokens[i + 1], '=')) {
                if (c.tokens[i].text == name) return &c;
                break;
            }
    return nullptr;
}

std::string_view entityValue(const DeclNode* parent, std::string_view name) {
    if (const DeclNode* n = entityField(parent, name))
        for (size_t i = 0; i + 1 < n->tokens.size(); ++i)
            if (isSymbol(n->tokens[i], '=')) return n->tokens[i + 1].text;
    return {};
}

bool EntityFile::initiallyActive(const LevelEntity& e) const {
    if (e.layers.empty()) return true;
    for (const std::string& l : e.layers)
        if (std::find(initialLayers.begin(), initialLayers.end(), l) != initialLayers.end()) return true;
    return false;
}

bool parseEntities(std::string_view data, EntityFile& out, std::string& error,
                   const std::function<void(const LevelEntity&, const DeclNode*)>& visit) {
    out = EntityFile();
    DeclLexer lex(data);
    DeclToken t;
    if (!lex.next(t, error)) return false;
    const bool header = t.text == "Version";
    if (!lex.next(t, error)) return false;
    if (!header || t.text != "3") return failText(error, "entities: unsupported version", lex, t);
    for (;;) {
        if (!lex.next(t, error)) return false;
        if (t.kind == DeclToken::Kind::End) return true;
        if (t.text != "entity") return failText(error, "entities: expected 'entity'", lex, t);
        const DeclToken start = t;
        int depth = 0;
        do {
            if (!lex.next(t, error)) return false;
            if (t.kind == DeclToken::Kind::End) return failText(error, "entities: missing '}' for entity", lex, start);
            depth += isSymbol(t, '{') ? 1 : isSymbol(t, '}') ? -1 : 0;
        } while (depth > 0);
        Decl decl;
        if (!decl.parse(std::string(data.substr(start.offset, t.offset + t.text.size() - start.offset)), error)) {
            error = "entities: entity at line " + std::to_string(lex.lineAt(start.offset)) + ": " + error;
            return false;
        }
        const DeclNode* def = decl.root().find("entity.entityDef");
        if (!def) return failText(error, "entities: entity without entityDef", lex, start);
        out.entities.push_back(toEntity(*def, decl.root().find("entity.layers")));
        const DeclNode* edit = entityField(def, "edit");
        if (out.entities.back().className == "idWorldspawn")
            if (const DeclNode* l = entityField(edit, "initialLayers"))
                for (const DeclNode& c : l->children)
                    if (c.key() != "num") out.initialLayers.emplace_back(c.value());
        if (visit) visit(out.entities.back(), edit);
    }
}

const LevelEntity* defaultPlayerStart(const EntityFile& file) {
    const LevelEntity* best = nullptr;
    int bestRank = 0;
    for (const LevelEntity& e : file.entities) {
        if (e.className != "idPlayerStart") continue;
        std::string name = e.name;
        for (char& c : name) c = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        const int rank = 1 + (name.find("fromwasteland") != std::string::npos ||
                              name.find("from_wasteland") != std::string::npos) +
                         2 * file.initiallyActive(e);
        if (rank > bestRank) {
            bestRank = rank;
            best = &e;
        }
    }
    return best;
}

int ProcFile::areaAt(float x, float y, float z) const {
    if (nodes.empty()) return numAreas > 0 ? 0 : -1;
    int32_t i = 0;
    while (i >= 0) {
        const ProcNode& n = nodes[size_t(i)];
        i = n.child[n.plane[0] * x + n.plane[1] * y + n.plane[2] * z + n.plane[3] > 0 ? 0 : 1];
    }
    return -1 - i;
}

bool parseProc(std::string_view data, ProcFile& out, std::string& error) {
    out = ProcFile();
    DeclLexer lex(data);
    DeclToken t;
    auto next = [&] { return lex.next(t, error) && t.kind != DeclToken::Kind::End; };
    auto expect = [&](std::string_view s) { return next() && t.text == s; };
    auto integer = [&](int32_t& v) {
        double d;
        if (!next() || !parseDeclNumber(t.text, d) || !(std::fabs(d) < 2e9) || d != std::floor(d)) return false;
        v = int32_t(d);
        return true;
    };
    int32_t portals = 0, count = 0;
    if (!expect("mapProcFile005")) return failText(error, "proc: unknown version", lex, t);
    if (!expect("interAreaPortals") || !expect("{") || !integer(out.numAreas) || !integer(portals) || out.numAreas < 0)
        return failText(error, "proc: bad area section", lex, t);
    while (!isSymbol(t, '}'))  // no file seen has any portals; skip them if one does
        if (!next()) return failText(error, "proc: text ends early", lex, t);
    // The node section is missing when there is only one area.
    if (!lex.next(t, error)) return false;
    if (t.kind == DeclToken::Kind::End) return true;
    // A node takes well over 8 characters, which bounds the count.
    if (t.text != "nodes" || !expect("{") || !integer(count) || count < 0 || size_t(count) > data.size() / 8)
        return failText(error, "proc: bad node section", lex, t);
    out.nodes.resize(size_t(count));
    for (int32_t i = 0; i < count; ++i) {
        ProcNode& n = out.nodes[size_t(i)];
        bool ok = expect("(");
        for (float& f : n.plane) ok = ok && next() && toFloat(t.text, f);
        ok = ok && expect(")");
        for (int32_t& c : n.child) ok = ok && integer(c) && (c < 0 ? c >= -out.numAreas : c > i && c < count);
        if (!ok) return failText(error, "proc: bad node", lex, t);
    }
    if (!expect("}")) return failText(error, "proc: text ends early", lex, t);
    return true;
}

bool parseAmbient(const uint8_t* data, size_t size, AmbientGrid& out, std::string& error) {
    out = AmbientGrid();
    Reader r{data, data ? size : 0};
    const uint32_t magic = r.u32(), nodes = r.u32(), samples = r.u32();
    if (!r.ok || magic != 0x21155701) {
        error = "ambient: not an ambient grid";
        return false;
    }
    if (uint64_t(nodes) * 16 + uint64_t(samples) * 24 != r.left) {
        error = "ambient: size does not match";
        return false;
    }
    out.nodes.resize(nodes);
    for (size_t i = 0; i < nodes; ++i) {
        const uint8_t* p = r.take(16);
        for (size_t k = 0; k < 8; ++k) {
            const uint16_t c = uint16_t(p[2 * k] << 8 | p[2 * k + 1]);
            out.nodes[i][k] = c;
            const uint16_t index = c & uint16_t(~AmbientGrid::kLeaf);
            if ((c & AmbientGrid::kLeaf) ? index >= samples : index >= nodes) {
                error = "ambient: bad child";
                return false;
            }
        }
    }
    out.samples.resize(samples);
    for (auto& s : out.samples) std::memcpy(s.data(), r.take(24), 24);
    return true;
}

}  // namespace rage
