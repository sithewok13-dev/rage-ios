// Whether somebody has a controller in his hands, and whether the game has to wait because that is gone. The app tells what
// happens and what is in front of the game at that moment.
#pragma once

namespace rage::app {

class PadWatch {
public:
    // Game: nothing is in front of it, and it goes on by itself, also a talk, a shop or the way up again. Waiting: a menu, a
    // panel, or something of the system: it stands still until somebody presses. Coming: a level loads or a film plays, and the
    // game goes on after it without a press.
    enum class Front { Game, Waiting, Coming };

    bool inUse() const { return inUse_; }  // the last input came from a controller: the frame shows and the glass has no buttons
    bool held() const { return held_; }     // and it was a press or a push, not only that one is there

    void used() { inUse_ = held_ = true, gone_ = false; }
    void touched() { touched_ = true, inUse_ = held_ = gone_ = false; }
    // One is there, or has become the first of several. Whoever has not touched the glass yet sees from the start what its
    // buttons would press. That does not mean that somebody holds it.
    void came() { inUse_ |= !touched_; }
    // The one in use. True if the game has to wait now. Another one may be left: that is in nobody's hands.
    bool left(Front front) {
        if (!inUse_) return false;
        inUse_ = held_ = false;
        gone_ = front == Front::Coming;
        return front == Front::Game;
    }
    // What was in front of the game is over. True if it has to wait after all.
    bool goesOn(Front front) {
        if (!gone_ || front == Front::Coming) return false;
        gone_ = false;
        return front == Front::Game;
    }
    // Without the frame nobody knows what he would press: then the first press only brings it. True if it did.
    bool onlyShows(Front front) {
        if (inUse_ || front != Front::Waiting) return false;
        used();
        return true;
    }

private:
    bool inUse_ = false, held_ = false, touched_ = false, gone_ = false;
};

}  // namespace rage::app
