// The graphs of animations that settlers move about in. A node is a clip; its edges lead to the nodes that may
// follow, so that getting from one pose to another goes through the clips made for it.
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

class AnimWeb {
public:
    struct Node {
        std::string name;  // "rifle_relaxed/idle"
        std::string clip;  // an alias or the full name of a clip
        bool loops = false;
        std::vector<int> next;
    };
    explicit AnimWeb(const Field& decl);

    int find(std::string_view name) const;  // -1 if there is none
    const Node& node(int i) const { return nodes_[size_t(i)]; }
    size_t size() const { return nodes_.size(); }
    // The nodes from `from`, which is left out, up to `to` over the fewest edges. Without a way it is just `to`.
    std::vector<int> path(int from, int to) const;
    // The pose for talking that belongs to an idle one: "idle3" leads to "idle3_interact". -1 if there is none.
    int talkNode(int idle) const;

private:
    std::vector<Node> nodes_;
    std::map<std::string, int> byName_;  // lower case
};

// Splits "ai/settlers/hagar/dan/body/rifle_relaxed/idle" into the web's decl and the node's name.
bool splitWebNode(std::string_view path, std::string& web, std::string& node);

}  // namespace rage::game
