// What we would like to know from players who remember the original, for the menu's page "Played the original?". It never
// comes up by itself. A question is only asked of somebody who has met what it is about. The answers stay on the device
// and go into the text that the player sends by hand, see feedback.h.
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rage::game {
class Deeds;
}

namespace rage::app {

struct Question {
    std::string id;                    // under which the answer is kept: not to be changed, nor used again
    std::string title, ask;            // a word or two; one question
    std::vector<std::string> answers;  // short: each is a button
    std::string more;                  // what a line of the player's own could add
    std::vector<std::string> met;      // names of Deeds, one of them is enough; "won/*": whatever begins so
};
// In the order in which they are asked. To change them, change the table in questions.cpp.
const std::vector<Question>& questions();
// The ids of those that can be asked of whoever has done that.
std::vector<std::string> questionsFor(const game::Deeds& deeds);

struct Answer {
    std::string answer, words;  // the button that was chosen; may be empty
    std::string version;        // of the app, as what was slow then may not be now
};

class Answers {
public:
    static constexpr size_t kMostWords = 400;  // bytes
    void set(const std::string& id, Answer answer);  // one without an answer is none
    const Answer* find(const std::string& id) const;
    bool empty() const { return all_.empty(); }
    size_t size() const { return all_.size(); }

    // To be kept. What makes no sense is left out.
    std::string text() const;
    static Answers parse(std::string_view text);
    // To be read, for the feedback; empty without answers.
    std::string told() const;

private:
    std::map<std::string, Answer> all_;
};

}  // namespace rage::app
