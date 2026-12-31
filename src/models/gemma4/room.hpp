// src/models/gemma4/room.hpp - the card's free room beside the caches: read_gemma4_room (the plan and the pool's
// part 0), and the model's per-part pool / lend helpers that live in room.cpp.
#pragma once

#include "basalt/models/gemma4/vram_room.hpp"

#include <cstdint>
#include <string>

namespace basalt::models::gemma4 {

bool read_gemma4_room(uint64_t card_spare, uint64_t vision_room, VramRoom& out, std::string& err);

}  // namespace basalt::models::gemma4
