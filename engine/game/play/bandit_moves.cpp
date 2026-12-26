#include "engine/game/play/bandit_moves.h"

#include <algorithm>

#include "engine/game/story/anim_web.h"

namespace rage::game {
namespace {

constexpr const char* kFolders[] = {"_override", "_traversal"};
constexpr std::string_view kEntrance = "animoverride_entrance_";
constexpr size_t kLongestChain = 5;

bool ends(std::string_view s, std::string_view with) { return s.size() >= with.size() && s.substr(s.size() - with.size()) == with; }

bool isMove(const std::string& node) {
    const std::string_view folder = std::string_view(node).substr(0, node.find('/'));
    return folder.size() < node.size() && (ends(folder, kFolders[0]) || ends(folder, kFolders[1]));
}

}  // namespace

MoveTable::MoveTable(const AnimWeb& web, std::string_view webName) {
    const std::string name = lowerName(webName);
    const size_t first = name.find('/'), second = first == name.npos ? first : name.find('/', first + 1);
    if (second != name.npos) family_ = name.substr(0, second + 1);
    std::vector<int> as(web.size(), -1);
    for (size_t i = 0; i < web.size(); ++i) {
        const AnimWeb::Node& n = web.node(int(i));
        if (!n.clip.empty()) clips_[lowerName(n.name)] = n.clip;
        if (!isMove(n.name) || n.clip.empty()) continue;
        as[i] = int(moves_.size());
        byName_[n.name] = as[i];
        moves_.push_back({n.name, n.clip, {}});
    }
    for (size_t i = 0; i < web.size(); ++i)
        if (as[i] >= 0)
            for (int n : web.node(int(i)).next)
                if (n >= 0 && size_t(n) < as.size() && as[size_t(n)] >= 0 && n != int(i)) moves_[size_t(as[i])].next.push_back(as[size_t(n)]);
}

std::string MoveTable::clipOf(std::string_view node) const {
    std::string web, name;
    if (!splitWebNode(node, web, name)) name = std::string(node);
    const auto it = clips_.find(lowerName(name));
    return it == clips_.end() ? std::string() : it->second;
}

int MoveTable::find(std::string_view asWritten, const std::string& prefix, bool anyWeapon) const {
    std::string name = lowerName(asWritten);
    const std::string own = prefix.empty() ? "hands" : lowerName(prefix);
    if (name.compare(0, kEntrance.size(), kEntrance) == 0) {
        name.erase(0, kEntrance.size());
        name.erase(std::remove(name.begin(), name.end(), '_'), name.end());
    } else {
        const size_t last = name.rfind('/');
        if (last == name.npos) return -1;
        const size_t before = last == 0 ? name.npos : name.rfind('/', last - 1);
        const std::string folder = name.substr(before == name.npos ? 0 : before + 1, last - (before == name.npos ? 0 : before + 1));
        const bool mine = folder == "$weaponoverride" || folder == own + kFolders[0] || folder == own + kFolders[1];
        if (!mine && !anyWeapon) return -1;
        if (!family_.empty() && before != name.npos && name.compare(0, family_.size(), family_) != 0) return -1;
        name.erase(0, last + 1);
    }
    for (const char* folder : kFolders)
        if (const auto it = byName_.find(own + folder + "/" + name); it != byName_.end()) return it->second;
    return -1;
}

std::vector<std::string> MoveTable::chain(int first, std::mt19937& rng) const {
    std::vector<std::string> clips;
    std::vector<int> seen;
    for (int at = first; at >= 0 && size_t(at) < moves_.size() && clips.size() < kLongestChain;) {
        clips.push_back(moves_[size_t(at)].clip);
        seen.push_back(at);
        std::vector<int> can;
        for (int n : moves_[size_t(at)].next)
            if (std::find(seen.begin(), seen.end(), n) == seen.end()) can.push_back(n);
        at = can.empty() ? -1 : can[rng() % can.size()];
    }
    return clips;
}

}  // namespace rage::game
