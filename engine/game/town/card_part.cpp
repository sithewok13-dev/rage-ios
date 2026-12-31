// The tables for the card game in a level, and the set of cards that one is offered there.
#include "engine/game/play/part.h"
#include "engine/game/town/card_screen.h"
#include "engine/game/town/town_part.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr const char* kStateKey = "cards";
constexpr const char* kBetKey = "cards bet";
constexpr size_t kMostNames = 64;

class CardTableLogic : public EntityLogic {
public:
    const char* prompt(World&, const Entity& self) override { return self.fields.boolean("playerUsable", true) ? "Play cards" : nullptr; }
    void use(World& w, Entity& self, EntityId user) override { w.emit(Event::Type::Signal, self.id, user, "play cards"); }
    void activate(World& w, Entity& self, EntityId by) override { use(w, self, by); }
};

class CardPart : public GamePart {
public:
    const char* name() const override { return "cards"; }
    void classes(World& w) override {
        w.registerClass("idMiniGameVolume_RCG", [] { return std::make_unique<CardTableLogic>(); });
    }

    void begin(Game& g) override {
        story_ = g.story();
        if (!story_) return;
        returnBet(g, kBetKey);
        const auto it = g.story()->extras().find(kStateKey);
        if (it == g.story()->extras().end()) return;
        StateIo io(it->second);
        CardTable::Decks d;
        decks(io, d);
        if (!io.failed()) decks_ = std::move(d);
    }

    Screen* screen() override { return screen_ && !screen_->closed() ? screen_.get() : nullptr; }

    void step(Game& g, const GameInput&) override {
        if (!screen_) return;
        screen_->step(kDt);
        for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye());
        if (!screen_->closed()) return;
        shut();
        g.log("screen closed");
        World& w = g.world();
        const Entity* self = w.get(at_);
        if (!self) return;
        w.activateByName(self->fields.text(!sale_ ? "endInteraction" : bought_ ? "acceptTarget" : "rejectTarget"), w.player());
    }

    void event(Game& g, const Event& e) override {
        World& w = g.world();
        if (e.type == Event::Type::Died && e.entity == w.player()) return shut();  // with what is on the table
        const Entity* self = e.type == Event::Type::Signal ? w.get(e.entity) : nullptr;
        if (!self) return;
        if (e.text == "show gui" && e.text2.empty()) explain_ = true;
        if (g.screen() || screen_) return;
        if (e.text == "play cards") play(g, *self);
        else if (e.text == "show gui" && e.text2 == "SHOWGUI_CARDS_PURCHASE") offer(g, *self);
    }

    void state(StateIo& io) override {
        if (!io.reading() && story_) keepBet(*story_, kBetKey, screen_.get());
    }

private:
    void shut() {
        screen_.reset();
        if (story_) keepBet(*story_, kBetKey, nullptr);
    }
    static TextSource texts(Game& g) {
        const GameAssets& a = g.assets();
        return [&a](const std::string& key) { return key.empty() ? std::string() : a.strings.get(key); };
    }
    static void decks(StateIo& io, CardTable::Decks& d) {
        uint8_t version = 1;
        io.io(version);
        if (version != 1) return io.fail();
        for (std::vector<std::string>& names : d) {
            const size_t n = io.count(names.size(), 4);
            if (n > kMostNames) return io.fail();
            names.resize(n);
            for (std::string& s : names) io.io(s);
        }
    }

    void open(Game& g, const Entity& self, std::unique_ptr<Screen> s, bool sale) {
        screen_ = std::move(s), at_ = self.id, sale_ = sale, bought_ = false;
        g.log("screen opened");
    }

    void play(Game& g, const Entity& self) {
        World& w = g.world();
        DeclLibrary& lib = *g.assets().decls;
        CardTalk talk;
        std::vector<DeckDef> all;
        // Whoever sits there is a target of the table.
        for (const std::string& t : self.targets) {
            const Entity* who = w.find(t);
            if (!who || !all.empty()) continue;
            all = decksOf(lib, who->fields);
            if (const Person* p = g.people() ? g.people()->find(who->id) : nullptr) talk.opponent = p->name();
        }
        const auto say = [&w, id = self.id](const char* what) {
            if (const Entity* e = w.get(id)) w.activateByName(e->fields.text(what), w.player());
        };
        talk.over = [say](bool won) { say(won ? "playerWinInteraction" : "playerLostInteraction"); };
        talk.keep = [this, &g](const CardTable::Decks& d) {
            decks_ = d;
            if (!g.story()) return;
            StateIo io;
            decks(io, decks_);
            g.story()->extras()[kStateKey] = std::move(io.bytes());
        };
        talk.explain = std::exchange(explain_, false);
        talk.bet = self.fields.text("betSound"), talk.win = self.fields.text("winSound"), talk.lose = self.fields.text("loseSound");
        open(g, self, makeCardScreen(lib, purseOf(g), texts(g), all, uint32_t(g.rng()()), decks_, std::move(talk)), false);
        say("beginInteraction");
    }

    void offer(Game& g, const Entity& self) {
        const std::string item = lowerName(self.fields.text("singlePurchaseItem"));
        Goods goods;
        if (!readGoods(*g.assets().decls, item, goods)) return g.log("no such thing to buy: " + item);
        if (g.inventory().count(item) > 0) return;  // somebody still finishing his sentence about it
        const TextSource text = texts(g);
        SaleOffer s;
        s.title = text(self.fields.text("guiString1")), s.text = text(self.fields.text("guiString2")), s.picture = goods.icon, s.price = goods.price;
        open(g, self, makeSaleScreen(purseOf(g), std::move(s), [this, &g, item, price = goods.price] {
            const Purse purse = purseOf(g);
            if (!purse.take(kDollars, price)) return;
            bought_ = receive(*g.assets().decls, purse, item, 1) > 0;
            if (!bought_) purse.give(kDollars, price);
        }), true);
    }

    Story* story_ = nullptr;
    std::unique_ptr<Screen> screen_;
    EntityId at_ = kNoEntity;
    bool sale_ = false, bought_ = false;
    bool explain_ = false;  // the next game is somebody's first
    CardTable::Decks decks_;
};

}  // namespace

std::unique_ptr<GamePart> makeCardPart() { return std::make_unique<CardPart>(); }

}  // namespace rage::game
