#include "engine/formats/material.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

#include "engine/formats/bimage.h"

namespace rage {
namespace {

constexpr size_t kMaxText = 4u << 20;
// The game measures "alphascale" in distances of its near plane, which its data does not tell (guess).
constexpr float kSoftUnit = 1;

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpace(s[a])) ++a;
    while (b > a && isSpace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string unquote(const std::string& s) {
    return s.size() >= 2 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s;
}

bool startsWith(const std::string& s, const char* p) { return s.compare(0, std::char_traits<char>::length(p), p) == 0; }
bool contains(const std::string& s, const char* p) { return s.find(p) != std::string::npos; }

// Drops // and /* */ comments, leaving quoted text alone.
std::string stripComments(const std::string& t) {
    std::string out;
    out.reserve(t.size());
    bool quoted = false;
    for (size_t i = 0; i < t.size(); ++i) {
        char c = t[i];
        if (c == '"') quoted = !quoted;
        if (c == '\n') quoted = false;
        if (!quoted && c == '/' && i + 1 < t.size() && t[i + 1] == '/') {
            while (i < t.size() && t[i] != '\n') ++i;
            out += '\n';
            continue;
        }
        if (!quoted && c == '/' && i + 1 < t.size() && t[i + 1] == '*') {
            size_t end = t.find("*/", i + 2);
            if (end == std::string::npos) break;
            i = end + 1;
            out += ' ';
            continue;
        }
        out += c;
    }
    return out;
}

std::vector<std::string> splitLines(const std::string& t) {
    std::vector<std::string> lines;
    size_t a = 0;
    while (a <= t.size()) {
        size_t b = t.find('\n', a);
        if (b == std::string::npos) b = t.size();
        lines.push_back(trim(t.substr(a, b - a)));
        a = b + 1;
    }
    return lines;
}

// Conditions as a PC Direct3D build sees them: only PC is defined.
bool condition(const std::string& line) {
    if (startsWith(line, "#ifdef")) return trim(line.substr(6)) == "PC";
    if (startsWith(line, "#ifndef")) return trim(line.substr(7)) != "PC";
    std::string expression;
    for (char c : line.substr(startsWith(line, "#elif") ? 5 : 3))
        if (!isSpace(c)) expression += c;
    return expression == "1" || expression == "defined(PC)";
}

std::string preprocess(const std::string& t) {
    enum Branch { Waiting, On, Finished };  // Finished: an earlier branch was taken
    std::string out;
    std::vector<Branch> stack;
    for (const std::string& line : splitLines(t)) {
        if (startsWith(line, "#if")) {
            stack.push_back(condition(line) ? On : Waiting);
        } else if (startsWith(line, "#el")) {
            if (stack.empty()) continue;
            Branch& b = stack.back();
            b = b != Waiting ? Finished : startsWith(line, "#else") || condition(line) ? On : Waiting;
        } else if (startsWith(line, "#endif")) {
            if (!stack.empty()) stack.pop_back();
        } else if (std::all_of(stack.begin(), stack.end(), [](Branch b) { return b == On; })) {
            out += line + "\n";
        }
    }
    return out;
}

struct Token {
    std::string text;
    bool quoted = false;
};

// Words, quoted strings and single braces.
std::vector<Token> tokenize(const std::string& t) {
    std::vector<Token> out;
    size_t i = 0;
    while (i < t.size()) {
        if (isSpace(t[i])) {
            ++i;
        } else if (t[i] == '"') {
            size_t end = t.find('"', i + 1);
            if (end == std::string::npos) end = t.size();
            out.push_back({t.substr(i + 1, end - i - 1), true});
            i = end + 1;
        } else if (t[i] == '{' || t[i] == '}') {
            out.push_back({std::string(1, t[i++]), false});
        } else {
            size_t a = i;
            while (i < t.size() && !isSpace(t[i]) && t[i] != '{' && t[i] != '}' && t[i] != '"') ++i;
            out.push_back({t.substr(a, i - a), false});
        }
    }
    return out;
}

// text[open] is '{'; returns the position of its partner or npos.
size_t closingBrace(const std::string& text, size_t open) {
    int depth = 0;
    for (size_t i = open; i < text.size(); ++i) {
        if (text[i] == '{') ++depth;
        if (text[i] == '}' && --depth == 0) return i;
    }
    return std::string::npos;
}

bool blendFactor(std::string s, BlendFactor& out) {
    if (startsWith(s, "gl_")) s.erase(0, 3);
    static const std::pair<const char*, BlendFactor> names[] = {
        {"zero", BlendFactor::Zero}, {"one", BlendFactor::One},
        {"src_color", BlendFactor::SrcColor}, {"one_minus_src_color", BlendFactor::OneMinusSrcColor},
        {"dst_color", BlendFactor::DstColor}, {"one_minus_dst_color", BlendFactor::OneMinusDstColor},
        {"src_alpha", BlendFactor::SrcAlpha}, {"one_minus_src_alpha", BlendFactor::OneMinusSrcAlpha},
        {"dst_alpha", BlendFactor::DstAlpha}, {"one_minus_dst_alpha", BlendFactor::OneMinusDstAlpha}};
    for (const auto& n : names)
        if (s == n.first) {
            out = n.second;
            return true;
        }
    return false;
}

bool parseState(const std::string& body, RenderState& s, std::string* error) {
    for (const std::string& line : splitLines(body)) {
        std::vector<Token> t = tokenize(lower(line));
        if (t.empty()) continue;
        const std::string& k = t[0].text;
        if (k == "blend") {
            if (t.size() < 3 || !blendFactor(t[1].text, s.src) || !blendFactor(t[2].text, s.dst)) {
                if (error) *error = "renderProg: bad blend: " + line;
                return false;
            }
            s.blend = true;
        } else if (k == "depthfunc" && t.size() > 1) {
            const std::string& f = t[1].text;
            if (contains(f, "always")) s.depthFunc = DepthFunc::Always;
            else if (contains(f, "lequal")) s.depthFunc = DepthFunc::LessEqual;
            else if (contains(f, "greater")) s.depthFunc = DepthFunc::Greater;
            else if (contains(f, "equal")) s.depthFunc = DepthFunc::Equal;
        } else if (k == "depthmask") {
            s.depthWrite = false;
        } else if (k == "colormask") {
            s.colorWrite = false;
        } else if (k == "alphamask") {
            s.alphaWrite = false;
        } else if (k == "twosided") {
            s.cull = CullMode::None;
        } else if (k == "backsided") {
            s.cull = CullMode::Front;
        } else if (k == "alphacoverage") {
            s.alphaToCoverage = true;
        } else if (k == "polygonoffset") {
            s.polygonOffset = true;
        }
    }
    return true;
}

// Parameters that only fed the tool that baked the page files.
bool bakedSource(const std::string& k) {
    return k == "diffusemap" || k == "bumpmap" || k == "specularmap" || k == "covermap" || k == "powermap" ||
           k == "virtualtransmap";
}
bool imageSlot(const std::string& k) {
    size_t n = k.size();
    while (n && k[n - 1] >= '0' && k[n - 1] <= '9') --n;
    return n > 3 && k.compare(n - 3, 3, "map") == 0 && !startsWith(k, "editor") && !bakedSource(k) &&
           k != "pagetablemap" && k != "vmtrpagetablemap" && k != "materialmap";
}

bool parseParts(const std::vector<Token>& t, MaterialDecl& m) {
    // "name" width height time { "name" hash time x y w h  "image" time ... } ...
    size_t i = 0;
    auto number = [&](int& v) {
        if (i >= t.size() || t[i].quoted || t[i].text == "{" || t[i].text == "}") return false;
        v = int(std::strtol(t[i++].text.c_str(), nullptr, 10));
        return true;
    };
    int skip;
    if (t.empty() || !t[i++].quoted || !number(m.partsWidth) || !number(m.partsHeight) || !number(skip)) return false;
    while (i < t.size()) {
        if (t[i++].text != "{" || i >= t.size() || !t[i].quoted) return false;
        MaterialPart p;
        p.material = normalizeImageName(t[i++].text);
        if (!number(skip) || !number(skip) || !number(p.x) || !number(p.y) || !number(p.width) || !number(p.height))
            return false;
        while (i < t.size() && t[i].text != "}") ++i;
        if (i++ >= t.size()) return false;
        m.parts.push_back(std::move(p));
    }
    return true;
}

using Pairs = std::vector<std::pair<std::string, std::string>>;
const std::string* lookup(const Pairs& list, const std::string& key) {
    for (auto it = list.rbegin(); it != list.rend(); ++it)
        if (it->first == key) return &it->second;
    return nullptr;
}

}  // namespace

bool parseRenderProg(const std::string& name, const std::string& source, RenderProg& out, std::string* error) {
    out = RenderProg();
    out.name = lower(name);
    if (source.size() > kMaxText) {
        if (error) *error = "renderProg: too large";
        return false;
    }
    std::string text = preprocess(stripComments(source));
    size_t open = text.find('{');
    size_t end = open == std::string::npos ? open : closingBrace(text, open);
    if (end == std::string::npos) {
        if (error) *error = "renderProg: unbalanced braces";
        return false;
    }
    // Top level: words, and named blocks.
    std::string word, previous;
    for (size_t i = open + 1; i < end; ++i) {
        char c = text[i];
        if (c == '{') {
            size_t close = closingBrace(text, i);
            if (close == std::string::npos || close > end) break;
            std::string body = text.substr(i + 1, close - i - 1);
            std::string block = word.empty() ? previous : lower(word);
            word.clear();
            previous.clear();
            if (block == "state") {
                out.hasState = true;
                if (!parseState(body, out.state, error)) return false;
            } else if (block == "parms") {
                std::vector<Token> t = tokenize(lower(body));
                for (size_t k = 0; k + 1 < t.size(); ++k)
                    if (t[k].text == "autospritetype") {
                        const std::string& type = t[k + 1].text == "=" && k + 2 < t.size() ? t[k + 2].text : t[k + 1].text;
                        out.spriteType = type[0] == '1' ? 1 : type[0] == '2' ? 2 : 0;
                    } else if (t[k].text == "stagesort") {
                        out.stageSort = t[k + 1].text == "=" && k + 2 < t.size() ? t[k + 2].text : t[k + 1].text;
                        while (!out.stageSort.empty() && out.stageSort.back() == ';') out.stageSort.pop_back();
                    }
            } else if (block == "hlsl_vp") {
                out.hasVertex = true;
                out.nearFades = contains(lower(body), "$particlefade");
            } else if (block == "hlsl_fp") {
                out.hasFragment = true;
                std::string fp = lower(body);
                out.soft = contains(fp, "computesoftparticlescale");
                for (size_t at = fp.find("clip"); at != std::string::npos && !out.clips; at = fp.find("clip", at + 4)) {
                    size_t j = at + 4;
                    while (j < fp.size() && isSpace(fp[j])) ++j;
                    bool wordStart = at == 0 || !(std::isalnum(static_cast<unsigned char>(fp[at - 1])) || fp[at - 1] == '_');
                    out.clips = wordStart && j < fp.size() && fp[j] == '(';
                }
                for (size_t at = fp.find('$'); at != std::string::npos; at = fp.find('$', at + 1)) {
                    size_t j = at + 1;
                    while (j < fp.size() && (std::isalnum(static_cast<unsigned char>(fp[j])) || fp[j] == '_')) ++j;
                    std::string s = fp.substr(at + 1, j - at - 1);
                    size_t n = s.size();
                    while (n && s[n - 1] >= '0' && s[n - 1] <= '9') --n;
                    if (n > 3 && s.compare(n - 3, 3, "map") == 0 && s != "usevirtualmap" &&
                        std::find(out.samplers.begin(), out.samplers.end(), s) == out.samplers.end())
                        out.samplers.push_back(s);
                }
            }
            i = close;
        } else if (isSpace(c)) {
            if (word.empty()) continue;
            if (previous == "inherit") out.inherit = lower(word);
            previous = lower(word);
            word.clear();
        } else {
            word += c;
        }
    }
    return true;
}

void RenderProgSet::add(RenderProg prog) {
    std::string key = lower(prog.name);
    progs_[key] = std::move(prog);
}

bool RenderProgSet::resolve(const std::string& name, RenderProg& out) const {
    auto it = progs_.find(lower(name));
    if (it == progs_.end()) return false;
    out = it->second;
    std::string parent = out.inherit;
    for (int depth = 0; depth < 8 && !parent.empty(); ++depth) {
        it = progs_.find(parent);
        if (it == progs_.end()) break;
        const RenderProg& p = it->second;
        // A state block replaces the parent's: children always restate the lines they share.
        if (!out.hasState && p.hasState) out.state = p.state, out.hasState = true;
        if (!out.hasFragment && p.hasFragment) out.clips = p.clips, out.samplers = p.samplers, out.soft = p.soft, out.hasFragment = true;
        if (!out.hasVertex && p.hasVertex) out.nearFades = p.nearFades, out.hasVertex = true;
        if (out.stageSort.empty()) out.stageSort = p.stageSort;
        if (!out.spriteType) out.spriteType = p.spriteType;
        parent = p.inherit;
    }
    return true;
}

void VirtualMapping::apply(float s, float t, float& vs, float& vt, bool clamp) const {
    auto wrap = [clamp](float v) { return clamp ? std::min(1.0f, std::max(0.0f, v)) : v - std::floor(v); };
    vs = wrap(s) * scaleS + biasS;
    vt = wrap(t) * scaleT + biasT;
}

const std::string* MaterialDecl::param(const std::string& key) const { return lookup(params, key); }
const std::string* MaterialDecl::program(const std::string& slot) const { return lookup(programs, slot); }
const std::string* MaterialDecl::image(const std::string& slot) const { return lookup(images, slot); }

bool MaterialDecl::constant(const std::string& key, float out[4]) const {
    const std::string* v = param(key);
    if (!v) return false;
    const char* p = v->c_str();
    bool vector = *p == '{';
    if (vector) ++p;
    int n = 0;
    while (n < 4) {
        while (isSpace(*p) || *p == ',') ++p;
        char* end;
        float f = std::strtof(p, &end);
        if (end == p) break;
        if (!std::isfinite(f)) return false;
        out[n++] = f;
        p = end;
        if (!vector) break;
    }
    while (isSpace(*p) || *p == ',') ++p;
    if (vector ? *p != '}' : *p != 0) return false;
    if (!n) return false;
    for (int i = n; i < 4; ++i) out[i] = vector ? 0 : out[0];
    return true;
}

const std::string* MaterialDecl::mainImage() const {
    // The atlas slots name the source picture; the matching transmap is only the engine's
    // run-time atlas of all of them. What begins with _ is made by the engine; of that, only white and the films
    // on screens are known here.
    for (const char* slot : {"transatlasmap", "transsortmap", "transmap", "spare1map", "texturemap", "transmap1", "transmap2",
                             "lightprojectmap", "envmap"})
        if (const std::string* i = image(slot))
            if (startsWith(*i, "_white") || startsWith(*i, "_video") || (*i)[0] != '_') return i;
    return nullptr;
}

bool parseMaterial(const std::string& name, const std::string& source, MaterialDecl& out, std::string* error) {
    out = MaterialDecl();
    auto fail = [&](const char* why) {
        if (error) *error = std::string("material: ") + why;
        return false;
    };
    if (source.size() > kMaxText) return fail("too large");
    out.name = normalizeImageName(name);
    std::string text = stripComments(source);
    size_t open = text.find('{');
    if (open == std::string::npos) return fail("no body");
    size_t end = closingBrace(text, open);
    if (end == std::string::npos) return fail("unbalanced braces");
    std::string body = text.substr(open + 1, end - open - 1);

    // One nested block is known, "materialmap { ... }". Take it out, then go line by line.
    size_t at = lower(body).find("materialmap");
    if (at != std::string::npos) {
        size_t a = at + 11;
        while (a < body.size() && isSpace(body[a])) ++a;
        if (a < body.size() && body[a] == '{') {
            size_t b = closingBrace(body, a);
            if (b == std::string::npos || !parseParts(tokenize(body.substr(a + 1, b - a - 1)), out))
                return fail("bad materialmap");
            body.erase(at, b + 1 - at);
        }
    }

    for (const std::string& line : splitLines(body)) {
        if (line.empty()) continue;
        size_t k = 0;
        while (k < line.size() && !isSpace(line[k]) && line[k] != '{') ++k;
        std::string key = lower(line.substr(0, k)), value = trim(line.substr(k));
        if (key.empty() || key == "}") continue;
        out.params.emplace_back(key, value);
        if (key.size() > 7 && key.compare(key.size() - 7, 7, "program") == 0) out.programs.emplace_back(key, lower(value));
        else if (imageSlot(key)) out.images.emplace_back(key, normalizeImageName(value));
    }

    float v[4];
    if (out.constant("virtualmapping", v)) {
        out.hasVirtualMapping = true;
        out.mapping.scaleS = v[0], out.mapping.scaleT = v[1], out.mapping.biasS = v[2], out.mapping.biasT = v[3];
    }
    if (out.constant("landdimensions", v) && v[0] > 0 && v[0] <= 4096) out.landDimensions = int(v[0]);
    if (out.constant("landdiffuseonly", v) && v[0] >= 0 && v[0] <= 2) out.landDiffuseOnly = int(v[0]);
    if (const std::string* s = out.param("surfacetype")) out.surfaceType = lower(*s);

    const std::string* stage = out.program("stageprogram");
    const std::string* page = out.program("virtualpageprogram");
    const std::string* land = out.param("landpagefile");
    if (land && !unquote(*land).empty()) {
        out.kind = MaterialKind::Unique;
        out.pageFile = lower(unquote(*land));
    } else if (out.hasVirtualMapping) {
        out.kind = MaterialKind::Vmtr;
        out.pageFile = "_vmtr";
    } else if (page && *page == "occludervmtr") {
        out.kind = MaterialKind::VmtrByPart;
        out.pageFile = "_vmtr";
    } else if (!out.images.empty() || (!out.programs.empty() && !(stage && *stage == "editordraw"))) {
        out.kind = MaterialKind::Images;
    }

    if (out.kind != MaterialKind::Images && out.kind != MaterialKind::Nothing) {
        out.alphaTest = out.param("covermap") != nullptr;
        for (const auto& p : out.programs) {
            if (startsWith(p.second, "occludertrans") || p.second == "occludercloth" || p.second == "weaponvmtrtrans")
                out.alphaTest = true;
            if (contains(p.second, "twoside") || p.second == "clothvmtr") out.twoSided = true;
        }
    }
    return true;
}

SurfaceBlend classifyBlend(const RenderState& s) {
    using F = BlendFactor;
    if (!s.blend) return SurfaceBlend::Opaque;
    auto is = [&](F a, F b) { return s.src == a && s.dst == b; };
    // dst alpha holds the game's dynamic shadow factor in the "trans" level pass, so that pass is
    // an opaque surface as far as colour goes.
    if (is(F::One, F::Zero) || is(F::DstAlpha, F::Zero)) return SurfaceBlend::Opaque;
    if (is(F::SrcAlpha, F::OneMinusSrcAlpha)) return SurfaceBlend::Alpha;
    if (is(F::One, F::OneMinusSrcAlpha)) return SurfaceBlend::Premultiplied;
    if (is(F::One, F::One)) return SurfaceBlend::Add;
    if (is(F::SrcAlpha, F::One)) return SurfaceBlend::AddAlpha;
    if (is(F::DstColor, F::Zero)) return SurfaceBlend::Multiply;
    if (is(F::DstColor, F::OneMinusSrcAlpha)) return SurfaceBlend::MultiplyAlpha;
    if (is(F::Zero, F::OneMinusSrcColor)) return SurfaceBlend::InverseMultiply;
    return SurfaceBlend::Other;
}

SurfaceState surfaceState(const MaterialDecl& m, const RenderProgSet& progs) {
    SurfaceState r;
    r.alphaTest = m.alphaTest;
    bool gui = false;
    const char* slots[] = {"stageprogram", "ambientprogram", "blendprogram", "addprogram"};
    // Virtual-textured props keep their opaque base; an addProgram there is an extra glow layer.
    size_t count = m.kind == MaterialKind::Images ? 4 : 2;
    for (size_t i = 0; i < count && r.program.empty(); ++i)
        if (const std::string* p = m.program(slots[i])) r.program = *p;
    RenderProg prog;
    if (!r.program.empty() && progs.resolve(r.program, prog)) {
        r.state = prog.state;
        // These write premultiplied colour and leave the blend state to the GUI code.
        gui = !prog.state.blend && (startsWith(r.program, "guiblend") || startsWith(r.program, "virtualgui"));
        if (m.kind == MaterialKind::Images) r.alphaTest = prog.clips && prog.stageSort == "sortcoverage";
        // What a material does not say has the value of the parameter's own declaration.
        const auto positive = [&](const char* key, float otherwise) {
            float v[4];
            return m.constant(key, v) && v[0] > 0 && v[0] < 1e3f ? v[0] : otherwise;
        };
        if (prog.nearFades) r.nearFade = positive("particlefade", 0.009f);
        if (prog.soft) r.softDepth = positive("alphascale", 64) * kSoftUnit;
        r.edgeFade = contains(r.program, "edgefade");
        r.spriteType = prog.spriteType;
    }
    // That of blood does not say how it blends. Its pictures are white where there is none.
    r.blend = gui ? SurfaceBlend::Premultiplied : r.program == "bloodsplatdecal" ? SurfaceBlend::Multiply : classifyBlend(r.state);
    if (m.twoSided) r.state.cull = CullMode::None;
    return r;
}

bool locatePage(float vs, float vt, int pagesWide, int level, PageAddress& out) {
    if (pagesWide <= 0 || level < 0 || level > 30 || (pagesWide >> level) == 0 || !std::isfinite(vs) || !std::isfinite(vt))
        return false;
    int wide = pagesWide >> level;
    auto axis = [wide](float v, int& page, float& pixel) {
        float p = std::min(std::max(v, 0.0f), 1.0f) * float(wide);
        page = std::min(int(p), wide - 1);
        pixel = float(kPageBorder) + (p - float(page)) * float(kPagePayload);
    };
    out.level = level;
    axis(vs, out.x, out.px);
    axis(vt, out.y, out.py);
    return true;
}

// They are counted along the mesh, not over the world: of the pools that are much longer than wide, one is given five times as
// many along it as across, and so its waves are as long as wide. The third is the foam's: most waters with a picture of it
// twice as large have half as many there.
void readWaterWaves(const MaterialDecl& decl, Vec4 waves[3]) {
    static const char* const kNames[3] = {"wavebumpscalebias1", "wavebumpscalebias2", "wavebumpscalebias3"};
    for (int i = 0; i < 3; ++i) {
        Vec4& w = waves[i];
        float s[4] = {w.x, w.y, w.z, w.w}, only[4] = {};
        decl.constant(kNames[i], s);
        if (decl.constant(std::string(kNames[i]) + ".xy", only)) s[0] = only[0], s[1] = only[1];
        // A whole number of times in the 1000 seconds after which the clock of pictures starts again, so that nothing jumps.
        const auto drift = [](float v) { return std::round(clampf(v, -10, 10) * 1000) / 1000; };
        w = {clampf(s[0], -100, 100), clampf(s[1], -100, 100), drift(s[2]), drift(s[3])};
    }
}

}  // namespace rage
