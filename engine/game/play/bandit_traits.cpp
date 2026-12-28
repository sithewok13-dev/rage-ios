#include "engine/game/play/bandit_traits.h"

#include "engine/game/play/factions.h"

#include <algorithm>

namespace rage::game {
namespace {

// Most times are in milliseconds, but some decls have seconds.
float span(const Field& f, std::string_view path, float fallback) {
    const double v = f.number(path, -1);
    return v < 0 ? fallback : float(v < 100 ? v : v / 1000);
}

// `skill` counts from 0, the easiest.
double bySkill(const Field& f, const std::string& path, int skill, double fallback) {
    return f.number(path + ".setting.setting[" + std::to_string(skill) + "]", fallback);
}

BanditTraits::Cover coverCaps(const Field* f) {
    BanditTraits::Cover c;
    if (!f) return c;
    c.left = f->boolean("fireLeanLeft"), c.right = f->boolean("fireLeanRight"), c.over = f->boolean("fireOver");
    c.blindLeft = f->boolean("blindfireLeft"), c.blindRight = f->boolean("blindfireRight"), c.blindOver = f->boolean("blindfireOver");
    return c;
}

int priorityOf(const std::string& s) {
    return s == "AIVOICEPRIORITY_HIGH" ? 3 : s == "AIVOICEPRIORITY_MED" ? 2 : s == "AIVOICEPRIORITY_NONE" ? 0 : 1;
}

float chance(const Field& f, std::string_view path) { return std::clamp(float(f.number(path)) / 100, 0.0f, 1.0f); }

}  // namespace

float damageOf(DeclLibrary& decls, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find("damage", name);
    return d ? float(d->number("edit.maxDamage")) : 0;
}

float pushOf(DeclLibrary& decls, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find("damage", name);
    return d ? clampf(float(d->number("edit.knockBack")), 0, 10000) : 0;
}

BanditTraits readTraits(DeclLibrary& decls, const Field& edit, const std::string& prefix, int skill) {
    BanditTraits t;
    const Field* whole = decls.find("aibehavior", edit.text("aiEditable.behaviors.decl"));
    if (const Field* b = whole ? whole->find("edit") : nullptr) {
        for (const std::string& role : b->names("rolePreferenceOrder")) {
            t.flanks |= role == "ROLE_FLANK";
            t.charges |= role == "ROLE_CHARGE", t.throws |= role == "ROLE_THROW";
        }
        const std::vector<std::string> roles = b->names("rolePreferenceOrder");
        t.defends = !roles.empty() && roles[0] == "ROLE_DEFEND";
        const Field* uses = b->find("takeCoverBehaviors.usesForwardCover.setting.setting[" + std::to_string(skill) + "]");
        const Field* caps = b->find(prefix == "pistol" ? "forwardCoverCaps.pistolCoverCaps" : "forwardCoverCaps.rifleCoverCaps");
        if (caps) t.low = coverCaps(caps->find("crouchCaps")), t.high = coverCaps(caps->find("fullCaps"));
        const bool can = t.low.left || t.low.right || t.low.over || t.high.left || t.high.right;
        t.takesCover = can && (!uses || uses->value == "true" || uses->value == "1");
        t.hideMin = std::max(0.3f, float(bySkill(*b, "takeCoverBehaviors.minWaitInCoverTime", skill, double(t.hideMin) * 1000) / 1000));
        t.hideMax = std::max(t.hideMin, float(bySkill(*b, "takeCoverBehaviors.maxWaitInCoverTime", skill, double(t.hideMax) * 1000) / 1000));
        t.closeMelee = std::clamp(float(b->number("closeMeleeDist", t.closeMelee)), 40.0f, 160.0f);
        t.movingMelee = std::clamp(float(b->number("movingMeleeDist", 0)), 0.0f, 400.0f);
        t.mediumMelee = std::clamp(float(b->number("mediumMeleeDist")), 0.0f, 1000.0f);
        t.longMelee = std::clamp(float(b->number("longMeleeDist")), 0.0f, 1000.0f);
        t.meleeWaitMin = span(*b, "minCloseMeleeInterval", 0);
        t.meleeWaitMax = std::max(t.meleeWaitMin, span(*b, "maxCloseMeleeInterval", 0));
        t.leapLead = std::clamp(float(b->number("leapAttackTargetExtrapolate")), 0.0f, 1.0f);
        t.dives = chance(*b, "dodging.gunfireForwardDiveChance");
        t.divesAside = chance(*b, "dodging.gunfireHeavyDiveNoCoverChance");
        t.aimedDives = float(bySkill(*b, "dodging.aimForwardDiveChance", skill, 0)) / 100;
        t.aimedAside = chance(*b, "dodging.aimHeavyDiveNoCoverChance");
        const std::string heart = b->text("intimidation.minConfidenceLevel");
        t.fears = heart.empty() && !roles.empty();
        t.fearsNear = float(b->number("intimidation.closeEnemyFactor", 1));
        t.cowers = b->boolean("usesAvoid") && b->boolean("usesAvoidCower");
        t.flinches = chance(*b, "dodging.gunfireFlinchChance");
        t.dodgeMin = span(*b, "dodging.minAimDodgeInterval", t.dodgeMin);
        t.dodgeMax = std::max(t.dodgeMin, span(*b, "dodging.maxAimDodgeInterval", t.dodgeMax));
        if (b->boolean("usesAvoid") && b->boolean("usesAvoidDive")) t.shuns = chance(*b, "dodging.avoidDiveChance");
        t.loseAfter = std::clamp(span(*b, "combatTimeoutInterval", t.loseAfter), 3.0f, 120.0f);
        if (b->boolean("usesSearch", true)) t.searches = std::clamp(span(*b, "searchTimeoutInterval", 0), 0.0f, 600.0f);
        t.minds = b->boolean("investigatesBody");
        t.woundedBelow = std::clamp(float(b->number("damageBehaviors.injuredRunThreshold", t.woundedBelow)), 0.0f, 1.0f);
        t.wounded = std::clamp(float(b->number("damageBehaviors.injuredChance", 100)) / 100, 0.0f, 1.0f);
        t.staggers[0] = float(b->number("damageBehaviors.staggerThresholdStanding", t.staggers[0]));
        t.staggers[1] = float(b->number("damageBehaviors.staggerThresholdWalking", t.staggers[1]));
        t.staggers[2] = float(b->number("damageBehaviors.staggerThresholdRunning", t.staggers[2]));
        t.staggerWait = span(*b, "damageBehaviors.minStaggerPainInterval", -1);
        t.tauntsHit = chance(*b, "rageBehaviors.tauntRageAfterHitEnemyChance");
        t.tauntsKill = chance(*b, "rageBehaviors.tauntRageAfterKillingEnemyChance");
        t.ragesHurt = chance(*b, "rageBehaviors.angryRageAfterHurtChance");
        t.leapChance = float(b->number("leapAttackChance")) / 100;
        t.leapMin = float(b->number("minLeapAttackDistance")), t.leapMax = float(b->number("maxLeapAttackDistance"));
        t.leapWaitMin = span(*b, "minLeapAttackInterval", t.leapWaitMin);
        t.leapWaitMax = std::max(t.leapWaitMin, span(*b, "maxLeapAttackInterval", t.leapWaitMax));
        t.throwMin = span(*b, "minThrowInterval", t.throwMin);
        t.throwMax = std::max(t.throwMin, span(*b, "maxThrowInterval", t.throwMax));
        t.throwError = float(bySkill(*b, "maxThrowError", skill, t.throwError));
        t.punch = damageOf(decls, b->text("closeMeleePunchDamage"));
        t.kick = damageOf(decls, b->text("closeMeleeKickDamage"));
        t.punchPush = pushOf(decls, b->text("closeMeleePunchDamage")), t.kickPush = pushOf(decls, b->text("closeMeleeKickDamage"));
    }
    t.clan = edit.text("aiEditable.behaviors.declBehaviorVo");
    whole = decls.find("aibehaviorvo", edit.text("aiEditable.behaviors.declBehaviorVo"));
    if (const Field* v = whole ? whole->find("edit") : nullptr)
        for (const Field& group : v->children)
            for (const Field& event : group.children) {
                BanditTraits::Line line;
                line.voiceOver = event.text("voiceOver"), line.sound = event.text("shader");
                if (line.voiceOver.empty() && line.sound.empty()) continue;
                line.chance = std::clamp(float(event.number("playChance", 100)) / 100, 0.0f, 1.0f);
                line.wait = span(event, "interval", 0);
                line.waitMost = std::max(line.wait, span(event, "intervalMax", 0));
                line.own = event.text("controller") == "VC_SELF";
                line.alone = !event.boolean("dontPlayIfGroupDead", true);
                line.priority = priorityOf(event.text("priority"));
                t.lines[group.key + "." + event.key] = std::move(line);
            }
    return t;
}

namespace {
std::string attitudeTo(DeclLibrary& decls, const std::string& own, const char* other) {
    if (const Field* f = own.empty() ? nullptr : decls.find("faction", own))
        for (const Field* r : f->list("edit.relationships.relationships"))
            if (sameName(r->text("otherFaction"), other)) return r->text("attitude");
    return {};
}
}  // namespace

bool fightsBesidePlayer(DeclLibrary& decls, const Field& edit) {
    // Their factionType says bandit, as if they fought on that side.
    const std::string own = edit.text("faction.myFaction");
    return edit.text("factionType") == "FACTIONTYPE_BANDIT" && attitudeTo(decls, own, "faction/bandits") == "ATTITUDE_HATE" && attitudeTo(decls, own, "faction/player") != "ATTITUDE_HATE";
}

bool hostileToPlayer(DeclLibrary& decls, const Field& edit) {
    Factions f(decls);
    return f.hostile(Factions::sideOf(edit), Factions::player());
}

}  // namespace rage::game
