// A generated level so that everything runs without game data.
#pragma once
#include "engine/scene/scene.h"

namespace rage {

// Two rooms joined by a stepped hall, then a ramp down to a walled yard with instanced crates, a
// see-through fence (Mask), a glass pane (Blend) and a slope too steep to climb. Lighting is
// baked into vertex colours; the crates are lit at run time. Units are metres.
Scene makeTestLevel();

}  // namespace rage
