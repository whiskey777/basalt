// src/models/gemma4/room.cpp - the card's free room beside the caches: the plan's and the pool's reads of it, the
// per-part pool budgets, and the vision encoder's lend of the prompt path's buffers (lend_room / refill).
#include "models/gemma4/room.hpp"

#include "models/gemma4/model.hpp"
#include "models/gemma4/prompt.hpp"

#include "basalt/core/cuda_error.hpp"
#include "basalt/core/gpu_mem_info.hpp"
#include "basalt/core/on_device.hpp"
#include "basalt/log.hpp"

#include <cuda_runtime.h>

namespace basalt::models::gemma4 {

bool read_gemma4_room(uint64_t card_spare, uint64_t vision_room, VramRoom& out, std::string& err) {
    size_t avail_b = 0, raw_b = 0, total_b = 0;
    cudaError_t e = basalt::core::gpu_mem_info_after_reserve((size_t) card_spare, &avail_b, &total_b);
    if (e == cudaSuccess && avail_b == 0) e = basalt::core::gpu_mem_info(&raw_b, &total_b);
    if (e != cudaSuccess) {
        err = "cannot read free device memory: " + basalt::core::cuda_error_text(e);
        (void) cudaGetLastError();
        return false;
    }
    out = compute_vram_room(avail_b, raw_b, card_spare, vision_room);
    return true;
}

bool Gemma4Model::pool_room(int part, uint64_t& room, std::string& err) const {
    if (part != 0) {
        core::OnDevice here(card_device(part));
        size_t free_b = 0, total_b = 0;
        if (basalt::core::gpu_mem_info(&free_b, &total_b) != cudaSuccess) { err = "cannot read free device memory"; return false; }
        room = free_b > pool_spare_[(size_t) part] ? free_b - pool_spare_[(size_t) part] : 0;
        return true;
    }
    VramRoom r;
    if (!read_gemma4_room(card_spare_, vision_room_, r, err)) return false;
    room = r.avail;
    return true;
}

bool Gemma4Model::planned_split_wide(int cut) const {
    if (!geo().moe()) return true;
    return cut > 0 && (size_t) cut <= split_wide_cuts_.size() && split_wide_cuts_[(size_t) cut - 1] != 0;
}

int Gemma4Model::window_rows() const {
    const bool wide = split() ? planned_split_wide(cut_) && !experts_off() : !experts_off();
    return gemma4::window_rows(sessions(), wide);
}

uint64_t Gemma4Model::pool_room(int part) const {
    core::OnDevice here(card_device(part));
    size_t free_b = 0, total_b = 0;
    basalt::core::gpu_mem_info(&free_b, &total_b);
    return free_b > pool_spare_[(size_t) part] ? free_b - pool_spare_[(size_t) part] : 0;
}

// [vision] ENC runs between calls, each of which syncs its stream: nothing reads the prompt path's buffers until refill.
bool Gemma4Model::lend_room(uint64_t bytes, std::string& err) {
    if (prompt_) {
        prompt_->park();
        parked_ = true;
    }
    uint64_t avail_b = 0;
    auto probe = [&]() {
        size_t ab = 0, total_b = 0;
        if (const cudaError_t e = basalt::core::gpu_mem_info_after_reserve((size_t) card_spare_, &ab, &total_b); e != cudaSuccess) {
            (void) cudaGetLastError();
            refill();
            err = "cannot read free device memory: " + basalt::core::cuda_error_text(e);
            return false;
        }
        avail_b = ab;
        return true;
    };
    if (!probe()) return false;
    if (avail_b >= bytes) return true;
    if (tier_[0] && tier_[0]->main_card_homes() == 0 && !tier_[0]->frozen()) {
        cudaDeviceSynchronize();
        tier_[0]->settle();
        tier_[0]->shrink();
        vis_lent_ = true;
        if (!probe()) return false;
        if (avail_b >= bytes) return true;
        if (!(tier_[0]->partial_lend() && (avail_b > 0 ? tier_[0]->lend_bytes(bytes - avail_b) : tier_[0]->lend(bytes))))
            tier_[0]->lend_all();
        if (!probe()) return false;
        if (avail_b >= bytes) return true;
    }
    refill();
    err = "no device memory for the image encoder (" + std::to_string((unsigned long long) (bytes >> 20)) + " MiB beside the card's " +
          std::to_string((unsigned long long) (card_spare_ >> 20)) + " MiB spare; " + std::to_string((unsigned long long) (avail_b >> 20)) +
          " MiB available with the prompt path's buffers lent)";
    return false;
}

void Gemma4Model::refill() {
    if (parked_) {
        parked_ = false;
        std::string err;
        if (prompt_ && !prompt_->unpark(err)) {
            // no prompt may run without them: the card is out of memory it just had
            basalt::log::error("basalt gemma4", "the prompt path's buffers lent to the image encoder cannot come back to the card: %s",
                               err.c_str());
            std::abort();
        }
    }
    if (vis_lent_ && tier_[0]) {
        vis_lent_ = false;
        std::string e;
        if (!tier_[0]->reclaim(e, /*restore=*/true))
            basalt::log::warn("basalt gemma4", "the expert tier stays small after vision: %s", e.c_str());
        tier_[0]->grow();
    }
}

}  // namespace basalt::models::gemma4
