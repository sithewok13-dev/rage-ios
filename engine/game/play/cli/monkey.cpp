#include "engine/game/play/cli/monkey.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "engine/game/app/journal.h"
#include "engine/game/app/menu_facts.h"
#include "engine/game/app/menu_layout.h"
#include "engine/game/opening/opening_classes.h"
#include "engine/game/play/tryout.h"
#include "engine/game/race/race_part.h"
#include "engine/game/story/story.h"
#include "engine/game/town/screen.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr bool GameInput::*const kButtons[] = {
    &GameInput::fire, &GameInput::aim, &GameInput::jump, &GameInput::crouch, &GameInput::sprint, &GameInput::use, &GameInput::reload, &GameInput::nextWeapon, &GameInput::previousWeapon,
    &GameInput::nextAmmo, &GameInput::throwItem, &GameInput::nextThrowable, &GameInput::nextScope, &GameInput::gadget, &GameInput::melee, &GameInput::heal, &GameInput::accept,
    &GameInput::decline, &GameInput::boost, &GameInput::handbrake, &GameInput::recover, &GameInput::riseHold};

constexpr const char* kStill[] = {"idTarget", "idInfo", "idLight", "idSpeaker", "idParticle", "idStatic", "idCover", "idFunc", "idPlayerStart", "idEnvironment", "idTrigger", "idSound"};

bool number(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool number(const Mat4& m) {
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
            if (!std::isfinite(m.at(r, c))) return false;
    return true;
}
std::string told(const char* format, double a, double b, double c) {
    char text[160];
    std::snprintf(text, sizeof text, format, a, b, c);
    return text;
}

}  // namespace

void Monkey::wrong(const std::string& what) {
    if (what == said_) return;
    said_ = what, ++found_;
    const Vec3 p = game().playerFeet();
    const HudState h = game().hud();
    host_.say("MONKEY " + what + told(" at (%.0f %.0f %.0f)", double(p.x), double(p.y), double(p.z)) + " in " + game().assets().map + ", \"" + h.prompt + "\", \"" + h.title + "\" \"" + h.text + "\"");
}

void Monkey::look() {
    Game& g = game();
    const GameView v = g.picture();
    const HudState h = g.hud();
    if (!number(g.playerFeet()) || !number(g.playerVelocity())) return wrong("the player is nowhere");
    if (!number(v.eye) || !std::isfinite(v.yaw + v.pitch + v.roll + v.fovY + v.fade)) return wrong("the view is no view");
    if (!std::isfinite(h.health + h.spread + h.aim + h.hurtYaw + h.fade + h.wayYaw + h.wayMeters + h.speed + h.boost + h.vehicleHealth + h.heat + h.charge + h.lockYaw + h.lockPitch + h.signal)) wrong("the screen shows what is no number");
    DynamicFrame f;
    g.draw(f);
    for (const auto* list : {&f.world, &f.viewModel})
        for (const DynamicInstance& i : *list)
            if (!number(i.transform)) return wrong("drawn nowhere: mesh " + std::to_string(i.mesh));
    for (const Sprite& s : f.sprites)
        if (!number(s.position) || !std::isfinite(s.size + s.aspect + s.turn + s.color.x + s.color.w)) return wrong("a sprite is nowhere");
    for (const PaletteMatrix& j : f.joints)
        for (size_t k = 0; k < sizeof j / sizeof(float); ++k)
            if (!std::isfinite(reinterpret_cast<const float*>(&j)[k])) return wrong("a body is nowhere");
}

void Monkey::picture(float dt, const GameInput& in) {
    host_.picture(dt, in);
    played_ += double(dt);
    Game& g = game();
    falls_ = !g.driving() && !g.playerGrounded() && g.playerAlive() && g.playerVelocity().z < -300 ? falls_ + double(dt) : 0;
    if (falls_ > 8) wrong("he falls and falls"), falls_ = 0;
    haptics_.update(g.hud(), dt);
    goOn();
}

void Monkey::goOn() {
    Game& g = game();
    if (g.leaving()) {
        came_ = played_, host_.menu("travel");
        begun_ = game().playerFeet(), home_ = game().assets().map, arrived_ = true;
        return;
    }
    if (g.failed() || g.finished()) host_.menu("last");
}

void Monkey::mood() {
    moodFor_ = roll(0.1f, 3);
    const float r = roll(0, 1);
    way_ = r < 0.45f ? Way::Noise : r < 0.6f ? Way::Mash : r < 0.8f ? Way::Arrow : r < 0.95f ? Way::Fight : Way::Still;
    const float turn = roll(0, 2 * kPi), far = chance(0.7f) ? 1.0f : roll(0, 1);
    forward_ = chance(0.5f) ? far : std::cos(turn) * far, right_ = chance(0.5f) ? 0 : std::sin(turn) * far;
    yaw_ = chance(0.4f) ? 0 : roll(-6, 6), pitch_ = chance(0.7f) ? 0 : roll(-3, 3);
    throttle_ = chance(0.5f) ? 0 : roll(-1, 1);
    often_ = way_ == Way::Mash ? 0.4f : roll(0, 0.03f);
    held_ = 0;
    for (size_t i = 0; i < std::size(kButtons); ++i) held_ |= uint32_t(chance(0.08f)) << i;
}

GameInput Monkey::thumbs(float dt) {
    if ((moodFor_ -= dt) <= 0) mood();
    Game& g = game();
    GameInput in;
    if (way_ == Way::Still) return in;
    if (!g.driving() && g.phase() == Game::Phase::Playing && !g.screen()) {
        if (way_ == Way::Arrow && g.hud().way) in = host_.bot().toward(g.guide().roadEnd());
        else if (way_ == Way::Fight) in = host_.bot().stay();
    }
    if (way_ == Way::Noise || way_ == Way::Mash || g.driving()) {
        in.forward = forward_, in.right = right_, in.throttle = throttle_;
        in.yaw = yaw_ * dt, in.pitch = pitch_ * dt;
        if (chance(0.002f)) in.yaw = roll(-3, 3);  // a flick
    }
    for (size_t i = 0; i < std::size(kButtons); ++i) in.*kButtons[i] |= (held_ >> i & 1) || chance(often_);
    if (chance(often_)) in.weapon = int(pick(g.inventory().weapons().size() + 1)) - 1;
    // He came in by a door, and stands before it: it would be in and out all the time.
    if (in.use && played_ < came_ + 45 && transitionAt(g.world(), g.playerFeet(), g.yaw()) != kNoEntity) in.use = false;
    if (g.rising()) in.riseLeft = uint8_t(pick(5)), in.riseRight = uint8_t(pick(5));
    if (const HudState h = g.rising() ? g.hud() : HudState(); h.rise.on && chance(0.7f)) in.riseLeft = h.rise.left, in.riseRight = h.rise.right, in.riseHold = h.rise.aiming && chance(0.1f);
    return in;
}

void Monkey::work(Screen& s) {
    const ScreenSize size{chance(0.8f) ? 874.0f : roll(560, 1400), 402};
    const Page page = s.page(size);
    if (chance(0.3f)) return s.key(PadKey(pick(10)));
    std::vector<const Widget*> there;
    for (const Widget& w : page.widgets)
        if (!w.id.empty() && w.enabled && w.kind != Widget::Kind::Text && w.kind != Widget::Kind::Card) there.push_back(&w);
    if (!there.empty()) s.press(there[pick(there.size())]->id);
}

void Monkey::board() {
    Game& g = game();
    if (g.driving() || !g.car() || !g.playerAlive()) return;
    const Vehicle& v = g.car()->vehicle;
    g.placePlayer(v.position() + cross(v.up(), v.forward()) * 110, 0);
    for (int i = 0; i < 300 && game().car() && !game().driving(); ++i) {
        GameInput in = host_.bot().toward(game().car()->vehicle.position());
        in.use = i % 20 == 10;
        picture(1 / 60.0f, in);
    }
    host_.say(game().driving() ? "  monkey: drives" : "  monkey: does not get in");
}

bool Monkey::leaveBy(EntityId way) {
    const double was = came_;
    const Game* const before = &game();
    if (chance(0.5f)) board();
    if (&game() != before || came_ != was) return true;  // he has rolled in there already
    Game& g = game();
    host_.say("  monkey: leaves by " + g.world().get(way)->name + " for " + g.world().get(way)->fields.text("mapName"));
    g.world().activate(way, g.world().player());
    for (const double end = played_ + 20; played_ < end && came_ == was;) picture(1 / 60.0f, {});
    return came_ != was;
}

int Monkey::commute() {
    const std::string home = game().assets().map;
    // Only by a door that he could walk to and open; the levels also have some that nothing leads to.
    const auto opens = [&](const Entity& way) {
        World& w = game().world();
        const NavMesh& nav = game().assets().nav;
        for (const Entity& door : w.entities()) {
            if (!transitionAvailable(w, door)) continue;
            std::vector<std::string> next = door.targets;
            for (size_t i = 0; i < next.size() && i < 50; ++i) {
                const Entity* const t = w.find(next[i]);
                if (!t) continue;
                if (t->id == way.id) {
                    const Vec3 at = door.clipBounds.valid() ? door.clipBounds.center() : door.origin;
                    // Doors open for whoever comes, unless they are locked; what else stands there does not.
                    std::vector<Aabb> shut;
                    for (const Aabb& b : game().solids().obstacles(Mover::Player))
                        if (const Entity* const by = w.get(game().solids().ownerOf(b)); by && by->className.compare(0, 6, "idDoor") != 0) shut.push_back(b);
                    for (const Entity& e : w.entities())
                        if (const DoorLogic* const leaf = e.present() ? doorOf(w.get(e.id)) : nullptr; leaf && leaf->locked())
                            if (const Aabb box = game().solids().boxOf(e.id); box.valid()) shut.push_back(box);
                    if (const RoadNetwork& roads = game().assets().roads; !roads.empty()) {
                        if (length(at - game().playerFeet()) < 1000 || !roads.route(game().playerFeet(), at, RoadNetwork::Use::Walk, 200, shut).empty()) return true;
                        break;
                    }
                    if (nav.empty()) return true;
                    NavOptions o;
                    o.snapDistance = 200;
                    o.obstacles = shut.data(), o.obstacleCount = shut.size();
                    NavScratch scratch;
                    NavPath path;
                    const bool free = nav.findPath(game().playerFeet(), at, o, scratch, path) && path.complete;
                    if (free) return true;
                    break;
                }
                next.insert(next.end(), t->targets.begin(), t->targets.end());
            }
        }
        return false;
    };
    const auto walks = [&] {
        const Vec3 from = game().playerFeet();
        for (int k = 0; k < 120; ++k) {
            GameInput in;
            in.forward = k / 30 % 2 ? -1.0f : 1.0f, in.right = k / 60 ? 1.0f : 0.0f;
            picture(1 / 60.0f, in);
            if (length(game().playerFeet() - from) > 15 || game().driving()) return true;
        }
        return false;
    };
    const auto ways = [&](const std::string& to) {
        std::vector<EntityId> all;
        for (const Entity& e : game().world().entities())
            if (e.active && e.className == "idTarget_LevelTransition" && (to.empty() || lowerName(e.fields.text("mapName")) == lowerName(to)) && opens(e)) all.push_back(e.id);
        return all;
    };
    const auto moves = [&](const std::string& by) {
        host_.say(std::string("  monkey: came ") + (game().driving() ? "by car" : "on foot"));
        if (!free()) wrong("he cannot get on after " + by);
    };
    std::set<std::string> done;
    int n = 0;
    for (double end = played_ + 200; played_ < end && (game().phase() != Game::Phase::Playing || game().screen());) free();
    // Nobody leaves in the middle of a flight, a ride or a film, or before the first of them.
    while (!openingUnderWay(game().world().jobs(), home) && (n > 0 || walks()) && game().assets().map == home) {
        std::vector<EntityId> all = ways("");
        all.erase(std::remove_if(all.begin(), all.end(), [&](EntityId id) { return done.count(game().world().get(id)->name) > 0; }), all.end());
        if (all.empty()) break;
        const EntityId way = all[pick(all.size())];
        const std::string by = game().world().get(way)->name;
        done.insert(by);
        if (!leaveBy(way)) {
            host_.say("  monkey: that leads nowhere now");
            continue;
        }
        moves(by), ++n;
        if (game().assets().map == home) continue;
        const std::vector<EntityId> back = ways(home);
        if (back.empty()) {
            host_.say("  monkey: from " + game().assets().map + " there is no way back");
            break;
        }
        const EntityId over = back[pick(back.size())];
        const std::string name = game().world().get(over)->name;
        if (leaveBy(over)) moves(by + " and " + name), ++n;
    }
    host_.say("  monkey: " + std::to_string(n) + " journeys by " + std::to_string(done.size()) + " ways");
    return found_;
}

void Monkey::leave() {
    Game& g = game();
    if (g.phase() != Game::Phase::Playing || !g.playerAlive() || g.leaving() || !g.story()) return;
    std::vector<EntityId> ways;
    for (const Entity& e : g.world().entities())
        if (e.active && e.className == "idTarget_LevelTransition") ways.push_back(e.id);
    if (ways.empty()) return;
    const EntityId way = ways[pick(ways.size())];
    host_.say("  monkey: leaves by " + g.world().get(way)->name);
    g.world().activate(way, g.world().player());
}

void Monkey::wander() {
    Game& g = game();
    if (g.driving() || g.phase() != Game::Phase::Playing || g.screen()) return;
    // Each kind as often as any other, however many there are of it.
    std::map<std::string, std::vector<EntityId>> kinds;
    // Mostly what one can do something with, or to.
    const bool things = chance(0.7f);
    const auto still = [](const std::string& kind) {
        return std::any_of(std::begin(kStill), std::end(kStill), [&](const char* s) { return kind.compare(0, std::strlen(s), s) == 0; });
    };
    for (const Entity& e : g.world().entities())
        if (e.active && e.id != g.world().player() && number(e.origin) && !(things && still(e.className))) kinds[e.className].push_back(e.id);
    if (kinds.empty()) return;
    auto kind = kinds.begin();
    std::advance(kind, std::ptrdiff_t(pick(kinds.size())));
    const Entity* e = g.world().get(kind->second[pick(kind->second.size())]);
    const float turn = roll(0, 2 * kPi);
    const Vec3 middle = e->clip && e->clipBounds.valid() ? e->clipBounds.center() : e->origin, from = middle + Vec3{std::cos(turn), std::sin(turn), 0} * roll(0, 70) + Vec3{0, 0, 30};
    TraceHit floor;
    // Only where there is a floor: below the level nobody can be.
    if (!g.solids().trace(from, from - Vec3{0, 0, 300}, kShotContents, floor) || floor.normal.z < 0.6f) return;
    host_.say("  monkey: beside " + e->name + " (" + e->className + ")");
    g.placePlayer(floor.position + Vec3{0, 0, 2}, std::atan2(middle.y - from.y, middle.x - from.x));
}

bool Monkey::openMenu() {
    Game& g = game();
    const auto facts = [&] {
        app::MenuFacts f;
        f.playing = f.story = f.campaign = true, f.place = g.assets().map;
        app::tellOfGame(f, g);
        for (const TryOut& t : tryOuts()) f.tryOuts.push_back({t.title, t.text, ""});
        f.levels = {"One", "Another"};
        return f;
    };
    menu_.open(facts(), settings_, chance(0.5f) ? app::MenuPage::Game : app::MenuPage(pick(5)));
    for (size_t n = 1 + pick(25); n-- > 0 && menu_.isOpen();) {
        host_.picture(0, {});
        app::layMenu(menu_, app::TouchArea{874, 402, 59, 0, 59, 21}, [](const std::string& text, float size, bool, float width) { return size * (1 + float(text.size()) * size * 0.5f / std::max(1.0f, width)); });
        app::MenuCommand c;
        const int row = int(pick(menu_.rows().size() + 1));
        const float r = roll(0, 1);
        if (r < 0.5f) c = menu_.press(row);
        else if (r < 0.6f) c = menu_.slide(row, roll(-0.1f, 1.1f));
        else if (r < 0.7f) c = menu_.step(row, chance(0.5f) ? 1 : -1);
        else if (r < 0.85f) c = menu_.key(app::MenuKey(pick(9)));
        else if (r < 0.95f) menu_.pickTab(int(pick(menu_.tabs().size() + 1)));
        else c = menu_.back();
        if (menu_.settings() != settings_) {
            settings_ = menu_.settings();
            g.senses().setAmount(settings_.senses), g.senses().setShaking(settings_.shaking), g.setTears(settings_.gore), g.setPlaces(settings_.places), g.tune(settings_.damageToPlayer(), settings_.assistAngle(), settings_.difficulty, settings_.help);
        }
        using Do = app::MenuCommand::Kind;
        if (c.kind != Do::None && c.kind != Do::Settings) host_.say("  monkey: the menu asks for " + std::to_string(int(c.kind)) + " " + c.item);
        switch (c.kind) {
        case Do::Resume: menu_.close(); return false;
        case Do::UseThing:
            menu_.close();
            if (isWeapon(c.item)) g.selectWeapon(c.item);
            else if (isThrowable(c.item)) g.selectThrowable(c.item);
            else if (!g.usable(c.item).empty()) g.useItem(c.item);
            return true;
        case Do::FollowJob: menu_.close(); if (g.story()) g.story()->follow(c.item); return true;
        case Do::Workbench: menu_.close(), g.openWorkbench(); return true;
        case Do::RaceAgain:
        case Do::LeaveRace:
            menu_.close();
            if (Race* race = Race::of(g)) c.kind == Do::RaceAgain ? race->restart(g) : race->leave(g);
            return true;
        case Do::SaveNow:
        case Do::SaveTo: if (g.calm()) host_.menu("save"); break;
        case Do::LastSave:
        case Do::Restart: menu_.close(); return host_.menu("last");
        default: break;
        }
        menu_.update(facts());
    }
    menu_.close();
    return false;
}

void Monkey::meddle() {
    Game& g = game();
    if (Screen* s = g.screen(); s && !chance(0.1f)) return work(*s);
    const auto say = [&](const std::string& what) { host_.say("  monkey: " + what); };
    // The app stands still behind its menu for some pictures, and then something is done from there.
    const auto pause = [&] { for (size_t n = pick(4); n-- > 0;) host_.picture(0, {}); };
    const float r = roll(0, 1);
    if (r < 0.2f) {
        if (!g.playerAlive() || g.driving()) return;
        const std::vector<Game::Choice> all = g.choices();
        if (all.empty()) return;
        const Game::Choice& c = all[pick(all.size())];
        // It lies open for a moment, and goes on as it was then.
        for (size_t n = pick(20); n-- > 0;) picture(1 / 60.0f, thumbs(1 / 60.0f));
        game().choose(c.weapon, c.rounds.empty() || chance(0.3f) ? "" : c.rounds[pick(c.rounds.size())].ammo);
    } else if (r < 0.45f) {
        const std::vector<Game::Thing> all = g.things();
        if (all.empty()) return;
        const std::string item = all[pick(all.size())].item;
        pause(), say("uses " + item);
        if (isWeapon(item)) g.selectWeapon(item);
        else if (isThrowable(item)) g.selectThrowable(item);
        else if (!g.usable(item).empty()) g.useItem(item);
        else if (GameInput in; isBandage(item)) in.heal = true, picture(1 / 60.0f, in);
    } else if (r < 0.5f) {
        pause(), say("workbench"), g.openWorkbench();
    } else if (r < 0.56f) {
        openMenu();
    } else if (r < 0.58f) {
        g.senses().setAmount(roll(0, 1)), g.senses().setShaking(chance(0.5f)), g.setTears(chance(0.7f)), g.setPlaces(chance(0.7f)), g.tune(roll(0.3f, 1.5f), roll(0, 0.1f), int(pick(4)), chance(0.5f));
    } else if (r < 0.63f) {
        pause(), app::readMarks(g), pause();
    } else if (r < 0.68f) {
        if (Race* race = Race::of(g)) pause(), chance(0.6f) ? (say("race again"), race->restart(g)) : (say("leaves the race"), race->leave(g));
    } else if (r < 0.73f) {
        const std::vector<Game::OpenJob> jobs = g.openJobs();
        if (Story* story = g.story(); story && !jobs.empty()) pause(), story->follow(chance(0.2f) ? "" : jobs[pick(jobs.size())].job);
    } else if (r < 0.82f) {
        // Put away in the middle of whatever it is, and on again, or gone meanwhile.
        const bool saved = g.canLeave() && host_.menu("save");
        pause(), say(saved ? "put away and saved" : "put away");
        if (chance(0.4f)) say("started again"), host_.menu("anew");
    } else if (r < 0.86f) {
        if (g.calm()) pause(), say("saves"), host_.menu("save");
    } else if (r < 0.9f) {
        pause(), say("on from the last save"), host_.menu("last");
    } else if (r < 0.91f) {
        pause(), say("back to the entrance"), host_.menu("entrance");
    } else if (r < 0.96f) {
        if (!host_.menu(r < 0.935f ? "another slot" : r < 0.945f ? "new game" : "picture")) host_.menu("picture");
    } else if (wild_) {
        wander();
    }
}

bool Monkey::free() {
    const double end = played_ + 200;
    double calm = 0;
    Vec3 from = game().playerFeet();
    bool drove = false;
    int turn = 0, tried = 0;
    while (played_ < end) {
        Game& g = game();
        GameInput in;
        const HudState h = g.hud();
        const int n = turn++;
        if (Screen* s = g.screen()) {
            calm = 0;
            if (n % 20 == 0) s->page({874, 402}), s->closable() && n % 400 < 200 ? s->press("close") : work(*s);
        } else if (h.offer) {
            in.decline = n % 20 == 0;
        } else if (g.phase() == Game::Phase::Cinematic) {
            in.use = n % 40 == 0, calm = 0;
        } else if (!g.playerAlive() || g.leaving() || h.fade > 0.3f || h.race.countdown) {
            calm = 0;
        } else {
            const Vec3 at = g.playerFeet();
            const bool drives = g.driving();
            if (calm == 0 || drives != drove) from = at, drove = drives, calm = 0;
            calm += 1 / 60.0;
            if (length(Vec3{at.x - from.x, at.y - from.y, 0}) > (drives ? 150 : 50)) return true;
            const int part = tried++ / 90;  // not from the start again when somebody was talked to in between
            if (drives) {
                in.forward = part % 2 ? -1.0f : 1.0f, in.right = part % 3 == 0 ? 0.0f : part % 3 == 1 ? 1.0f : -1.0f;
                in.recover = part % 4 == 3 && n % 60 == 0;
                in.use = part > 12 && n % 90 == 0;
            } else {
                in.forward = std::cos(float(part) * kPi / 4), in.right = std::sin(float(part) * kPi / 4);
                in.jump = n % 45 == 0 && part % 3 != 0, in.crouch = part % 16 >= 8;
                in.use = part > 1 && part % 16 < 6 && n % 50 == 0;
                in.melee = part > 8 && n % 70 == 0;
            }
        }
        picture(1 / 60.0f, in);
    }
    return false;
}

int Monkey::play(double seconds) {
    const double end = played_ + seconds;
    begun_ = game().playerFeet(), home_ = game().assets().map;
    int n = 0;
    while (played_ < end) {
        // Mostly even, now and then late, and sometimes faster than the game steps.
        const float r = roll(0, 1), dt = r < 0.8f ? 1 / 60.0f : r < 0.95f ? 1 / 120.0f : r < 0.99f ? roll(0.02f, 0.05f) : 0.1f;
        picture(dt, thumbs(dt));
        if (chance(game().screen() ? 0.1f : 0.006f)) meddle();
        if (wild_ && chance(0.003f)) wander();
        if (wild_ && chance(0.0012f)) leave();
        // What was left half done and kept with a level may hold him when he comes back into it.
        if (std::exchange(arrived_, false) && chance(0.4f) && !free()) wrong("came in and cannot get on");
        if (++n % 20 == 0) look();
    }
    const Game::Phase was = game().phase();
    bool on = free();
    if (!on && wild_ && game().assets().map == home_ && !game().driving()) host_.say("  monkey: once more from where it began"), game().placePlayer(begun_, 0), on = free();
    if (!on) {
        const HudState h = game().hud();
        wrong(std::string("he cannot get on: ") + (game().screen() ? "a screen stays open" : game().phase() == Game::Phase::Cinematic ? "a film goes on and on" : !game().playerAlive() ? "he stays dead" : h.fade > 0.3f ? "the picture stays black" : game().driving() ? "the car does not move" : "he does not move") +
              (was == Game::Phase::Cinematic ? ", began in a film" : ""));
    }
    return found_;
}

}  // namespace rage::game
