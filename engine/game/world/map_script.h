// Runs the simple functions of a map's own script, maps/<map>.script, straight from the user's copy of the game: chance,
// waiting, setting off, removing, showing and turning things. That is all that the sewers ask of theirs. It is not for
// every map: script objects and most functions of the engine are not known here, and what matters of those is written by
// hand in entities_script.cpp.
//
//   if (auto script = MapScript::parse(text)) installMapScript(world, script);   // before World::load
//
// main() then runs whenever the level is entered, but not when a saved game goes on. Entities that name a function in
// `call` start it. What a function is waiting for is saved with the level.
#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

class MapScript {
public:
    // Never fails: a function that cannot be read is left out, a call that is not known does nothing, and problems()
    // tells of both.
    static std::shared_ptr<const MapScript> parse(std::string_view text);

    bool has(std::string_view function) const { return find(function) >= 0; }
    std::vector<std::string> functions() const;
    const std::vector<std::string>& problems() const { return problems_; }

private:
    friend class MapScriptCompiler;
    friend class MapScriptHost;
    enum class Op : uint8_t {
        Number, Text, Thing,             // pushes numbers[a], texts[a], the entity named texts[a]
        Load, Store, LoadShared, StoreShared,  // variable a; storing keeps the value on the stack
        Binary, Not, Negate, Pop,        // a: see MapScriptCompiler
        Jump, JumpUnless,                // to a
        Call, Thread,                    // function a with b arguments; Call pushes what it returns
        System, Method,                  // texts[a] with b arguments, for Method after the entity; pushes a result
        Return                           // with the value on the stack
    };
    struct Instruction {
        Op op;
        int a = 0, b = 0;
    };
    struct Function {
        std::string name;
        int parameters = 0, variables = 0;  // parameters are the first variables
        int begin = 0, end = 0;             // in code_
    };
    int find(std::string_view function) const;

    std::vector<Instruction> code_;
    std::vector<double> numbers_;
    std::vector<std::string> texts_;
    std::vector<Function> functions_;
    std::unordered_map<std::string, int> byName_;
    int shared_ = 0;    // variables outside of functions
    uint64_t hash_ = 0;  // of the text and of how it is read
    std::vector<std::string> problems_;
};

// The functions of the script take the place of any written by hand under the same name.
void installMapScript(World& world, std::shared_ptr<const MapScript> script);

// Whether this map's script is one of those that can be left to MapScript as a whole.
bool runsMapScript(std::string_view map);

}  // namespace rage::game
