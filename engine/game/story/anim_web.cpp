#include "engine/game/story/anim_web.h"

#include <algorithm>

namespace rage::game {

AnimWeb::AnimWeb(const Field& decl) {
    std::vector<std::vector<std::string>> edges;
    const Field* webs = decl.child("subWebs");
    if (!webs) return;
    for (const Field& web : webs->children) {
        if (!sameName(web.key, "subWeb")) continue;
        for (const Field& n : web.children) {
            if (!sameName(n.key, "node")) continue;
            Node node;
            node.name = lowerName(web.value + "/" + n.value);
            // A tree may mix several clips; the first is the one played alone.
            if (const Field* alias = n.find("blendTrees.tree.anims.alias")) {
                node.clip = alias->text("name");
                node.loops = alias->text("wrap") == "WRAP_REPEAT";
            }
            std::vector<std::string> to;
            if (const Field* list = n.child("edges"))
                for (const Field& e : list->children)
                    if (const std::string state = e.text("toState"); !state.empty())
                        to.push_back(lowerName(e.text("toSubWeb", web.value) + "/" + state));
            if (!byName_.emplace(node.name, int(nodes_.size())).second) continue;
            nodes_.push_back(std::move(node));
            edges.push_back(std::move(to));
        }
    }
    for (size_t i = 0; i < nodes_.size(); ++i)
        for (const std::string& to : edges[i])
            if (const int n = find(to); n >= 0) nodes_[i].next.push_back(n);
}

int AnimWeb::find(std::string_view name) const {
    const auto it = byName_.find(lowerName(name));
    return it == byName_.end() ? -1 : it->second;
}

std::vector<int> AnimWeb::path(int from, int to) const {
    if (from == to || to < 0 || size_t(to) >= nodes_.size()) return {};
    if (from < 0 || size_t(from) >= nodes_.size()) return {to};
    std::vector<int> before(nodes_.size(), -1), queue{from};
    for (size_t i = 0; i < queue.size() && before[size_t(to)] < 0; ++i)
        for (int n : node(queue[i]).next)
            if (n != from && before[size_t(n)] < 0) before[size_t(n)] = queue[i], queue.push_back(n);
    if (before[size_t(to)] < 0) return {to};
    std::vector<int> out;
    for (int n = to; n != from; n = before[size_t(n)]) out.push_back(n);
    std::reverse(out.begin(), out.end());
    return out;
}

int AnimWeb::talkNode(int idle) const {
    if (idle < 0 || size_t(idle) >= nodes_.size()) return -1;
    return find(node(idle).name + "_interact");
}

bool splitWebNode(std::string_view path, std::string& web, std::string& node) {
    const size_t last = path.rfind('/');
    const size_t cut = last == path.npos || last == 0 ? path.npos : path.rfind('/', last - 1);
    if (cut == path.npos || cut == 0) return false;
    web = path.substr(0, cut), node = path.substr(cut + 1);
    return true;
}

}  // namespace rage::game
