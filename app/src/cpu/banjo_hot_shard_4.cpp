// banjo-nx (2026-10-22): bulk localized copies, shard 4 of 12 (tools/localize_native.py --bulk writes
// app/generated/hot/banjo_hot_bulk_4.inc from app/src/cpu/hot/localized_bulk.txt; docs/enhancements.md).
#include "cpu/banjo_hot_prelude.h"

// mirrorsedge-nx (2026-11-29, run 162): mirrorsedge_occlusion_real (me/mirrorsedge_occlusion.h). Unreal's
// FOcclusionQueryBatcher::BatchPrimitive (sub_827AD248; r3 = the batcher, r4 = the primitive's bounds: origin and
// extent, 24 bytes) returns the query the primitive's box goes into; the batcher's word at +0x20 counts the batch's
// primitives (1 = this one started it). The render thread notes which primitives each query issue held. Must come
// before banjo_hot_bulk_4.inc (the copy's hook reads TryCustomOverride).
#include <atomic>
#include "hot/n_827AD248.h"
#include "hot/n_8280CFE8.h"
#include "me/mirrorsedge_occlusion.h"
extern std::atomic<uint64_t> g_banjo_game_frames;

namespace banjo::hot {
template <>
[[gnu::always_inline]] inline bool TryCustomOverride<&n_827AD248::Native>(PPCContext& ctx, uint8_t* base) {
  if (::me::occlusion::g_mode.load(std::memory_order_relaxed) == 0) return false;
  const uint32_t batcher = ctx.r3.u32, bounds = ctx.r4.u32;
  if (bounds < 0x10000u || bounds > 0xFFFFFF00u) return false;
  uint64_t key = 0;
  float motion[3] = {0, 0, 0};
  if (!::me::occlusion::Exempt(base + bounds)) {
    key = ::me::occlusion::InfoKey(base, ctx.r23.u32, base + bounds);
    if (key)
      ::me::occlusion::Motion(ctx.r23.u32, base + bounds,
                              uint32_t(g_banjo_game_frames.load(std::memory_order_relaxed)), motion);
    else
      key = ::me::occlusion::BoundsKey(base + bounds);
  }
  float saved[3];
  bool keep = false;  // the margin barely fits before the near plane: never hidden (key 0)
  const bool widened = ::me::occlusion::Widen(base, bounds, saved, &keep, motion);  // the batcher copies the grown box
  if (keep) key = 0;
  n_827AD248::Native(ctx, base);
  if (widened) ::me::occlusion::Restore(base, bounds, saved);
  (void)batcher;
  if (const uint32_t query = ctx.r3.u32; query >= 0x10000u && query <= 0xFFFFFF00u) ::me::occlusion::NoteBatch(query, key);
  return true;
}

// Direct3D's Issue (sub_8280CFE8; r3 = the query, r4 = D3DISSUE flags, 1 = END): an occlusion query (type 9 at +4)
// ends on the record at +0x18 + 4 * N, N = its tile count at +148 (set by its BEGIN).
template <>
[[gnu::always_inline]] inline bool TryCustomOverride<&n_8280CFE8::Native>(PPCContext& ctx, uint8_t* base) {
  if (::me::occlusion::g_mode.load(std::memory_order_relaxed) == 0) return false;
  const uint32_t query = ctx.r3.u32, flags = ctx.r4.u32;
  n_8280CFE8::Native(ctx, base);
  if (!(flags & 1) || query < 0x10000u || query > 0xFFFFFE00u) return true;
  auto load32 = [base](uint32_t a) {
    uint32_t v;
    std::memcpy(&v, base + a, 4);
    return __builtin_bswap32(v);
  };
  if (load32(query + 4) != 9) return true;
  const uint32_t tiles = load32(query + 148);
  // The slot holds the record's CPU address; the ring's EVENT_WRITE_ZPD has its physical one, which for the
  // 0xE0000000 view (4 KB pages, where these records live) is 0x1000 further on (xmemory.cpp
  // PhysicalHeap::GetPhysicalAddress). Without it every record was keyed 64 records (0x40 each) off: runs 162-176.
  const uint32_t pointer = tiles < 16 ? load32(query + 0x18 + 4 * tiles) : 0;
  const uint32_t record = pointer ? (pointer & 0x1FFFFFFFu) + (pointer >= 0xE0000000u ? 0x1000u : 0u) : 0;
  if (!record) {
    ::me::occlusion::g_no_record.fetch_add(1, std::memory_order_relaxed);
    return true;
  }
  ::me::occlusion::NoteIssueEnd(query, record, tiles, uint32_t(g_banjo_game_frames.load(std::memory_order_relaxed)));
  return true;
}
}  // namespace banjo::hot

#include "hot/banjo_hot_bulk_4.inc"
