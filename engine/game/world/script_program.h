// Level scripts, read from the player's copy of the game when a level loads and turned into code for ScriptMachine.
// The language looks like C: functions, objects with members and methods, float, int, boolean, vector, string, decl and
// entity variables, $names for the entities of the level, 'x y z' for vectors, and threads.
//
// What cannot be read costs only the function it is in; problems() says which.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "engine/core/math.h"

namespace rage::game {

struct ScriptValue {
    enum class Kind : uint8_t { None, Number, Vector, Text, Entity };
    Kind kind = Kind::None;
    double number = 0;
    Vec3 vector;
    std::string text;
    int32_t entity = -1;

    static ScriptValue of(double v) { ScriptValue x; x.kind = Kind::Number, x.number = v; return x; }
    static ScriptValue of(Vec3 v) { ScriptValue x; x.kind = Kind::Vector, x.vector = v; return x; }
    static ScriptValue of(std::string v) { ScriptValue x; x.kind = Kind::Text, x.text = std::move(v); return x; }
    static ScriptValue ofEntity(int32_t id) { ScriptValue x; x.kind = id < 0 ? Kind::None : Kind::Entity, x.entity = id; return x; }

    bool truth() const;
    double asNumber() const;
    std::string asText() const;  // numbers without a fraction are written without one
};
// `op` is a character: + - * / % & | = (same) < > and the ones for "or the same", l and g.
ScriptValue scriptOperation(char op, const ScriptValue& a, const ScriptValue& b);

// The text of a script with the files that it includes in their places; `read` gives the text of one, empty if there is
// none. The paths are taken as below script/, wherever they start from. Every file comes once.
std::string withIncludes(std::string_view text, const std::function<std::string(const std::string& path)>& read);

class ScriptProgram {
public:
    enum class Type : uint8_t { Void, Float, Int, Bool, Vector, Text, Entity };
    enum class Op : uint8_t {
        Push,         // constants[a]
        Named,        // the entity called names[a]
        Self,
        Local, SetLocal, Member, SetMember, Global, SetGlobal,  // a: which; the ones that set take the top away
        Part, SetPart,    // a: component of a vector; SetPart has the vector below the number and leaves the vector
        Field, SetField,  // names[a] of the object of an entity; SetField has the entity below the value
        Copy, Drop,
        Not, Negative, Invert, Truth,
        Two,          // a: see scriptOperation
        Jump, JumpIfNot,  // to a
        // b: how many arguments, plus kThread to run it by itself. They leave a value.
        System,       // names[a]
        Method,       // names[a] of the entity below the arguments
        Function,     // functions[a]
        Own,          // functions[a], a method of the object the code belongs to
        Return,       // the top
    };
    static constexpr int kThread = 1 << 8;
    struct Instruction {
        Op op;
        int a = 0, b = 0;
    };
    struct Variable {
        std::string name;
        Type type = Type::Float;
    };
    struct Function {
        std::string name;    // "object::method" for methods
        int object = -1;
        size_t parameters = 0;
        std::vector<Variable> locals;  // the parameters first
        std::vector<Instruction> code;  // empty: declared, but missing or not readable
    };
    struct Object {
        std::string name;
        int base = -1;  // the object that it is made from
        std::vector<Variable> members;  // those of the base first
        std::map<std::string, int> methods;  // its own
    };

    // Reads a script. Names of functions and objects have to match in case, those of entities do not.
    // `derives`: "object a : b" has all that b has. Without it, as in the levels of the story, a only has its own.
    void read(std::string_view text, bool derives = false);

    int function(const std::string& name) const;            // -1: none, or without code
    int object(const std::string& name) const;              // ignoring case, as maps write it
    int method(int object, const std::string& name) const;  // also of its base; -1: none, or without code
    bool is(int object, int base) const;                    // the same, or made from it
    int overridden(int function, int object) const;         // by what an object of that kind has instead of that method

    const std::vector<ScriptValue>& constants() const { return constants_; }
    const std::vector<std::string>& names() const { return names_; }
    const std::vector<Function>& functions() const { return functions_; }
    const std::vector<Object>& objects() const { return objects_; }
    const std::vector<Variable>& globals() const { return globals_; }
    int beginning() const { return beginning_; }  // the function that gives the globals their first values
    const std::vector<std::string>& problems() const { return problems_; }
    uint64_t hash() const { return hash_; }  // of the text

private:
    friend class ScriptReader;
    std::vector<ScriptValue> constants_;
    std::vector<std::string> names_;
    std::vector<Function> functions_;
    std::map<std::string, int> functionOf_;
    std::vector<Object> objects_;
    std::vector<Variable> globals_;
    std::vector<std::string> problems_;
    int beginning_ = -1;
    uint64_t hash_ = 0;
};

// The value as a variable of the type keeps it.
ScriptValue scriptConvert(ScriptValue v, ScriptProgram::Type type);

// Numbers that scripts have names for and ScriptMachine deals with.
namespace script_constant {
constexpr int kUp = -1, kDown = -2, kLeft = -3, kRight = -4, kForward = -5, kBack = -6;  // for move()
constexpr int kOwnUp = -7, kOwnDown = -8, kOwnLeft = -9, kOwnRight = -10, kOwnForward = -11, kOwnBack = -12;  // the same, along its own axes
constexpr int kSolid = 1;  // of what something is made of
constexpr int kPlayerComes = 2097152;  // for waitForFlags(): somebody comes near
constexpr int kLivingAi = 1, kDeadAi = 2;                                                // for killByType()
}  // namespace script_constant

}  // namespace rage::game
