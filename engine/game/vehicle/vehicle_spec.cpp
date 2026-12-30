#include "engine/game/vehicle/vehicle_spec.h"

#include <algorithm>

#include "engine/formats/resources.h"

namespace rage::game {
namespace {

const char* const kSurfaceNames[kSurfaceTypes] = {
    "none",       "metal",   "stone",       "flesh",        "wood",         "cardboard",     "liquid",     "glass",
    "plastic",    "asphalt", "dirt",        "concrete",     "foliage",      "linoleum",      "fabric",     "rubber",
    "rock",       "steampipe", "waterpipe", "armor",        "sludge",       "impnest",       "hollowmetal", "fleshplayer",
    "shield",     "fleshdarkangel", "bloodpool", "vehicleshield", "ash",    "fleshmutant",   "thickpadding", "playerapcmetal",
    "ricketymetal", "ricketywood"};

// What a surface without sounds of its own sounds like.
const char* relative(const std::string& name) {
    if (name == "steampipe" || name == "waterpipe" || name == "armor" || name == "hollowmetal" || name == "playerapcmetal" || name == "ricketymetal")
        return "metal";
    if (name == "ricketywood") return "wood";
    if (name == "sludge" || name == "bloodpool") return "liquid";
    return "dirt";
}

}  // namespace

const char* surfaceName(uint32_t type) { return type < kSurfaceTypes ? kSurfaceNames[type] : kSurfaceNames[0]; }

DeclLibrary::Reader declReader(const GameData& game) {
    return [&game](const std::string& type, const std::string& name, std::string& text) {
        std::vector<uint8_t> bytes;
        std::string error;
        const GameData::Hit hit = game.findFile("generated/decls/" + lowerName(type) + "/" + lowerName(name) + ".decl");
        if (!hit || !game.read(hit, bytes, error)) return false;
        text.assign(bytes.begin(), bytes.end());
        return true;
    };
}

namespace {
const Field* armourEdit(DeclLibrary& decls, const char* type, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find(type, name);
    return d ? d->child("edit") : nullptr;
}
}  // namespace

std::vector<std::string> piecesOf(DeclLibrary& decls, const std::string& item) {
    std::vector<std::string> all;
    if (lowerName(item).compare(0, 23, "inventory/vehiclearmor/") != 0) return all;
    if (const Field* kit = armourEdit(decls, "vehiclearmorkit", item)) all = kit->names("armorItemDecls");
    else all.push_back(item);
    for (size_t i = 0; i < all.size() && all.size() < 64; ++i)
        if (const Field* a = armourEdit(decls, "vehiclearmor", all[i]))
            for (std::string& child : a->names("childItem")) all.push_back(std::move(child));
    for (std::string& name : all) name = lowerName(name);
    return all;
}

std::vector<std::string> wornBy(DeclLibrary& decls, const std::string& entityDef) {
    std::vector<std::string> out;
    const Field* def = armourEdit(decls, "entitydef", entityDef);
    for (const Field* i : def ? def->list("startingInventory") : std::vector<const Field*>())
        for (std::string& piece : piecesOf(decls, i->text("inventoryDecl")))
            if (out.size() < 64 && std::find(out.begin(), out.end(), piece) == out.end()) out.push_back(std::move(piece));
    return out;
}

void dress(DeclLibrary& decls, VehicleSpec& spec) {
    spec.bare.clear();
    std::vector<std::string> on;
    const auto jointOf = [&](const std::string& piece) {
        const Field* a = armourEdit(decls, "vehiclearmor", piece);
        return a ? lowerName(a->text("vehicleJointName")) : std::string();
    };
    for (const std::string& piece : spec.worn) on.push_back(jointOf(piece));
    const Field* def = armourEdit(decls, "entitydef", spec.entityDef);
    for (const Field* i : def ? def->list("detachableItemsBaseList") : std::vector<const Field*>())
        for (const std::string& piece : piecesOf(decls, i->text("decl")))
            if (std::string joint = jointOf(piece); !joint.empty() && spec.bare.size() < 256 && std::find(on.begin(), on.end(), joint) == on.end() &&
                                                    std::find(spec.bare.begin(), spec.bare.end(), joint) == spec.bare.end())
                spec.bare.push_back(std::move(joint));
}

bool readVehicleSpec(DeclLibrary& decls, const DeclLibrary::Reader& text, const std::string& entityDef, VehicleSpec& out, std::string& error) {
    VehicleSpec s;
    s.entityDef = entityDef;
    const Field* def = decls.find("entityDef", entityDef);
    if (!def) return error = entityDef + ": no such vehicle", false;
    s.decl = def->text("edit.vehicleProps");
    s.model = def->text("edit.renderModelInfo.model");
    s.skin = def->text("edit.normalSkin");
    const std::vector<const Field*> seats = def->list("edit.seatInfo");
    if (!seats.empty()) s.seatTag = seats[0]->text("tagName", s.seatTag), s.throwsDriver = seats[0]->boolean("isEasilyThrown", false);
    if (const Field* occupant = decls.find("entityDef", def->text("edit.occupantDef"))) s.occupantModel = occupant->text("edit.renderModelInfo.model");
    const Field* decl = decls.find("vehicle", s.decl);
    const Field* v = decl ? decl->child("edit") : nullptr;
    if (!v) return error = entityDef + ": its vehicle decl is missing", false;

    auto curve = [&](const Field& from, std::string_view path, CurveTable& into) {
        const std::string name = from.text(path);
        std::string body;
        if (!name.empty() && text("table", name, body)) into.parse(body);
    };
    auto positive = [](const Field& from, std::string_view path, float fallback) {
        const double value = from.number(path, fallback);
        return value > 0 && value < 1e6 ? float(value) : fallback;
    };
    s.clipModel = v->text("body.model");
    s.density = positive(*v, "body.density", 0);
    // The decls leave out what is as in the program. Those without a top speed, the Monarch among them, have gears up to
    // 110 and 120, and the others none that ends below it, so that must be 100.
    s.maxSpeed = positive(*v, "maxSpeed", 100) * kMilesPerHour;
    s.reverseSpeed = clampf(positive(*v, "maxReverseSpeed", s.reverseSpeed * s.maxSpeed / kMilesPerHour) * kMilesPerHour / s.maxSpeed, 0.05f, 1);
    s.brake = positive(*v, "brakeForce", s.brake);
    s.handbrake = positive(*v, "handBrakeForce", s.handbrake);
    s.handbrakeGrip = clampf(positive(*v, "handbrakeFrictionScale", s.handbrakeGrip), 0.05f, 1);
    s.rollStabilization = clampf(float(v->number("rollStabilization", s.rollStabilization)), 0, 1);
    s.setBoost(int(clampf(float(v->number("baseBoostUpgrade", 0)), 0, 9)));
    s.boostSpeed = clampf(positive(*v, "boostMaxSpeedScalar", s.boostSpeed), 1, 4);
    curve(*v, "motorTorque", s.torque);
    curve(*v, "steeringWheel.maxAngle", s.steerAngle);
    s.steerRate = positive(*v, "steeringWheel.speed", s.steerRate);
    s.steeringJoint = v->text("steeringWheel.jointName");
    s.steeringAxis = int(clampf(float(v->number("steeringWheel.rotationAxis", 0)), 0, 2));
    s.steeringSign = v->text("steeringWheel.rotationDirection") == "ROTATE_RIGHT" ? -1.0f : 1.0f;

    s.camera.pitch = float(v->number("camera.pitch", s.camera.pitch));
    s.camera.height = positive(*v, "camera.height", s.camera.height);
    s.camera.minRange = positive(*v, "camera.minRange", s.camera.minRange);
    s.camera.maxRange = std::max(s.camera.minRange, positive(*v, "camera.maxRange", s.camera.maxRange));

    for (const Field* f : v->list("wheels")) {
        WheelSpec w;
        w.joint = f->text("wheelJoint");
        if (w.joint.empty() || s.wheels.size() >= 16) continue;
        w.radius = clampf(positive(*f, "wheelRadius", w.radius), 1, 200);
        w.up = clampf(positive(*f, "suspensionUp", w.up), 1, 100);
        w.down = clampf(positive(*f, "suspensionDown", w.down), 1, 100);
        curve(*f, "friction_lateral", w.lateral);
        curve(*f, "friction_longitudinal", w.longitudinal);
        w.steering = clampf(float(f->number("steering", 0)), -1, 1);
        w.drive = f->boolean("hasDrive", true);
        w.handbrake = f->boolean("hasHandbrake", true);
        for (const Field* l : f->list("suspensionLever"))
            if (const std::string joint = l->text("joint"); !joint.empty())
                w.levers.push_back({joint, l->text("direction") == "DIR_ALIGN_TO" ? l->text("alignToJoint") : std::string()});
        s.wheels.push_back(std::move(w));
    }
    s.worn = wornBy(decls, entityDef), dress(decls, s);
    if (s.wheels.size() < 3) return error = entityDef + ": has no wheels", false;

    VehicleSpec::Sounds& o = s.sounds;
    if (const Field* f = v->find("sounds")) {
        for (const Field* g : f->list("gears"))
            o.gears.push_back({positive(*g, "maxSpeed", 55) * kMilesPerHour, g->text("loaded"), g->text("unloaded"), float(g->number("minPitch")), float(g->number("maxPitch")),
                               float(g->number("minVolume")), float(g->number("maxVolume"))});
        o.idle = f->text("idle.sound"), o.start = f->text("enterVehicle"), o.stop = f->text("engineStop");
        o.music = f->text("nonCombatMusic"), o.fightMusic = f->text("combatMusic"), o.fightMusic2 = f->text("combatMusic2");
        o.boost = f->text("boostParms.boost"), o.boostOverlay = f->text("boostParms.boostOverlay");
        o.boostFull = f->text("boostParms.boostFull"), o.boostEmpty = f->text("boostParms.boostEmpty");
        o.boostPitch = positive(*f, "boostParms.boostPitchModifier", 1);
        o.boostOverlayDelay = float(f->number("boostParms.boostOverlayDelay", 0.5));
        o.boostFade = float(f->number("boostParms.boostFadeOutTime", 1));
        o.wind = f->text("windParms.wind");
        curve(*f, "windParms.windVolumeTable", o.windVolume), curve(*f, "windParms.windPitchTable", o.windPitch);
        o.crash = f->text("crash.generic");
        o.landing[1] = f->text("landing.medium"), o.landing[0] = f->text("landing.easy", o.landing[1]), o.landing[2] = f->text("landing.hard", o.landing[1]);
        o.explode = f->text("explode"), o.lockedOn = f->text("lockOnWarningSound");
        o.crashCar = f->text("crash.vehicle", o.crash), o.impact[0] = f->text("impact.easy"), o.impact[1] = f->text("impact.medium"), o.impact[2] = f->text("impact.hard");
        for (size_t i = 0; i < kSurfaceTypes; ++i) {
            const Field* surface = f->find(std::string("surfaceList.") + kSurfaceNames[i]);
            if (!surface) surface = f->find(std::string("surfaceList.") + relative(kSurfaceNames[i]));
            if (surface) o.surfaces[i] = {surface->text("roll"), surface->text("skid"), surface->text("scrape")};
        }
        if (const Field* dirt = f->find("surfaceList.dirt"))
            curve(*dirt, "rollVolume", o.rollVolume), curve(*dirt, "rollPitch", o.rollPitch), curve(*dirt, "skidVolume", o.skidVolume);
    }
    out = std::move(s);
    return true;
}

void VehicleSpec::weigh(float volume) {
    // The unit of the torque is not known, so the buggy as it comes is the measure: 650 for 3645 pounds. The data has it 6 %
    // above the Cuprino and 15 % below the Monarch. Toys and enemies have other tables, which only give the shape.
    constexpr float kBuggy = 650 / 3645.0f, kBuggyPull = 640;
    const float pull = density > 0 && volume > 0 ? torque.highest() / (density * volume) / kBuggy : 0;
    if (pull > 0.5f && pull < 2) acceleration = kBuggyPull * pull;
}

void VehicleSpec::setBoost(int level) {
    // The data only numbers them. That the second lasts twice as long is known; three times for the third is a guess.
    const auto times = [](int l) { return l < 2 ? 1.0f : l == 2 ? 2.0f : 3.0f; };
    boostSeconds *= times(level) / times(boostLevel);
    boostLevel = level;
}

}  // namespace rage::game
