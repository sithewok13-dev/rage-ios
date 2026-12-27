#include "engine/game/play/gore.h"

#include <algorithm>

#include "engine/formats/bmodel.h"
#include "engine/formats/rage_level.h"
#include "engine/game/play/strings.h"

namespace rage::game {
namespace {

constexpr size_t kMostPieces = 64;

std::string modelName(std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    return lowerName(name);
}

// Those of a breakable, with the marks that they leave.
std::vector<GoreDef::Piece> piecesOf(DeclLibrary& decls, const std::string& name, const BrokenSource& broken) {
    std::vector<GoreDef::Piece> out;
    const Field* d = name.empty() ? nullptr : decls.find("breakable", lowerName(name));
    const std::string model = d ? modelName(d->text("model")) : std::string();
    if (model.empty() || !broken) return out;
    for (const Mat4& m : broken(model)) {
        if (out.size() >= kMostPieces) break;
        out.push_back({model + "#" + std::to_string(out.size()), m, {}, 0, 0, false});
    }
    // Counted from 1.
    const auto each = [&](const Field& block, auto&& f) {
        const Field* list = block.child("pieces");
        if (!list) return;
        for (const Field& p : list->children)
            for (const std::string* word : {&p.key, &p.value}) {
                const long n = std::strtol(word->c_str(), nullptr, 10);
                if (n > 0 && size_t(n) <= out.size()) f(out[size_t(n) - 1]);
            }
    };
    for (const Field& c : d->children) {
        if (sameName(c.key, "trail")) each(c, [](GoreDef::Piece& p) { p.trails = true; });
        const Field* materials = sameName(c.key, "decal") ? c.child("materials") : nullptr;
        if (!materials || materials->children.empty()) continue;
        const Field& first = materials->children[0];
        const std::string stain = modelName(first.key.empty() ? first.value : first.key);
        const float least = clampf(float(c.number("minSizeX", 16)), 1, 200), most = clampf(float(c.number("maxSizeX", 16)), least, 200);
        each(c, [&](GoreDef::Piece& p) { p.stain = stain, p.stainMin = least, p.stainMax = most; });
    }
    return out;
}

}  // namespace

std::vector<std::string> GoreDef::models() const {
    std::vector<std::string> out;
    for (const Piece& p : body) out.push_back(p.model);
    for (const Limb& l : limbs) {
        if (!l.stub.empty()) out.push_back(l.stub);
        for (const Piece& p : l.pieces) out.push_back(p.model);
    }
    return out;
}

std::vector<std::string> GoreDef::stains() const {
    std::vector<std::string> out;
    const auto add = [&](const std::vector<Piece>& pieces) {
        for (const Piece& p : pieces)
            if (!p.stain.empty()) out.push_back(p.stain);
    };
    add(body);
    for (const Limb& l : limbs) add(l.pieces);
    return out;
}

std::vector<Mat4> brokenPieces(const GameData& game, const std::string& model) {
    BrokenModel whole;
    std::string ignored;
    std::vector<Mat4> out;
    if (!loadBrokenModel(game, model, whole, ignored)) return out;
    for (const BrokenModel::Piece& p : whole.pieces) {
        Mat4 m;
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 4; ++column) m.m[column * 4 + row] = p.placement[row * 4 + column];
        out.push_back(m);
    }
    return out;
}

GoreDef readGore(DeclLibrary& decls, const std::string& name, const BrokenSource& broken) {
    GoreDef out;
    const Field* d = name.empty() ? nullptr : decls.find("gore", name);
    if (!d) return out;
    out.body = piecesOf(decls, d->text("edit.breakableDef"), broken);
    out.bodySound = d->text("edit.fullBodyGibSound");
    for (const Field* f : d->list("edit.gibData")) {
        if (out.limbs.size() >= 31) break;
        GoreDef::Limb l;
        l.joint = f->text("gibJoint"), l.holder = f->text("fxAttachJoint");
        for (const std::string& g : f->names("damageGroup")) l.groups.push_back(lowerName(g));
        l.stub = modelName(f->text("goreStub"));
        l.sound = f->text("gibSound");
        l.needs = float(f->number("damageRequiredToGib")), l.chance = float(f->number("chanceToGib", 1));
        l.dismembers = f->boolean("dismemberment"), l.beheads = f->boolean("decapitation");
        l.sprays = f->boolean("gibSpray.useSpray");
        const std::string what = f->text("spawnEntity");
        if (what.compare(0, 10, "breakable/") == 0) l.pieces = piecesOf(decls, what, broken);
        else if (const Field* prop = what.empty() ? nullptr : decls.entityDef(what))
            if (const std::string model = modelName(prop->text("edit.renderModelInfo.model")); !model.empty()) l.pieces.push_back({model, Mat4(), {}, 0, 0, true}), l.whole = true;
        out.limbs.push_back(std::move(l));
    }
    return out;
}

}  // namespace rage::game
