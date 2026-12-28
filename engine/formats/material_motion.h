// What a material's text says about values that change with the time; see engine/scene/motion.h.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "engine/formats/material.h"
#include "engine/scene/motion.h"

namespace rage {

using MotionTables = std::function<std::shared_ptr<const MotionTable>(const std::string&)>;  // by name; may give null

std::shared_ptr<const MotionTable> parseMotionTable(std::string_view text);  // null if it has no points

// The lines about `key` ("lightcolor", "lightrotation") with those that they need, one after the other. `start` is what
// the value is before the first of them. What cannot be read is left out, so that the value stays as it was.
Motion readMotion(const MaterialDecl& material, const std::string& key, Vec4 start, const MotionTables& tables);

}  // namespace rage
