// banjo-nx (2026-10-22): bulk localized copies, shard 5 of 12 (tools/localize_native.py --bulk writes
// app/generated/hot/banjo_hot_bulk_5.inc from app/src/cpu/hot/localized_bulk.txt; docs/enhancements.md).
#include "cpu/banjo_hot_prelude.h"

// mirrorsedge-nx (2026-11-29, run 155): Direct3D's IDirect3DQuery9::GetData (sub_8280D270, its localized copy in
// this shard) answered at once for occlusion queries. UE3 (sub_827AC7A8 / sub_827ACB38) calls it in a loop until it
// stops returning S_FALSE, and it returns S_FALSE until the ring's read pointer has passed the query: the native
// ring's executor runs a frame or more behind, so the render thread spun there ~18 % of its time (Prologue). The
// ring writes a fixed result for every query (me_native_system.cpp OcclusionQuery: end ZPass_A = 1000), so the value
// is known up front: the sum GetData makes of it, 1000 per tile record (1 with the device's flag at +10941 bit 1).
// Must come before banjo_hot_bulk_5.inc (TryCustomOverride is read by that copy's hook); if the tool ever moves
// 8280D270 to another shard, move this too (the start-up log line below says whether it runs).
#include "hot/n_8280D270.h"
#include "hot/n_827306C0.h"
#include "me/me_verify.h"
#include "me/mirrorsedge_occlusion.h"
extern std::atomic<uint64_t> g_banjo_game_frames;

REXCVAR_DEFINE_BOOL(mirrorsedge_query_instant, true, "Mirror's Edge",
                    "Occlusion queries answered at once in Direct3D's GetData with the result the native ring writes "
                    "for every query anyway (UE3 otherwise spins until the ring has passed the query). A/B target 72")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// Run 161 (measurement): every occlusion query answered with this many samples instead (0 = all occluded: how much
// drawing Unreal's occlusion culling could save at most). -1 = the computed value above.
REXCVAR_DEFINE_INT32(mirrorsedge_query_fixed, -1, "Mirror's Edge",
                     "Test: the sample count every occlusion query returns in GetData (-1 = the ring's own value)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// mirrorsedge-nx (2026-12-01, owner: cop and object glows through closed doors): UE3's depth prepass (sub_827306C0;
// r3 = the scene renderer) draws only the occluder meshes big enough on screen, and this game issues the occlusion
// queries (sub_827AD360, per view) right after it, so a glow behind a door, a car or a crate tested visible: their
// depth comes only in the base pass (where.nro: every query box sat after 70-300 depth-writing draws and before
// 110-440 more). The engine has the other order too: sub_82731360, after the base pass (sub_8272FBF0), issues them
// when renderer + 172 is 0. +172 (1 from the constructor sub_8272CDA8) is "use the depth prepass": sub_827306C0 draws
// the prepass and its queries only when it is set, so clearing it for the whole frame also dropped the prepass
// (after201: 516 depth-only draws -> 4, the scene's pixels shaded without early depth, docs run 140). So: +172 stays
// 1 through the prepass, and each view's word at +1656 (sub_827AD360 returns at once while it is set; nothing else in
// the prepass reads it) is set there, so the prepass draws but issues nothing; then +1656 goes back and +172 to 0,
// and sub_82731360 issues the queries against the whole opaque depth. The next prepass sets +172 again. The results
// reach Unreal frames later anyway, so the later issue costs nothing.
REXCVAR_DEFINE_BOOL(mirrorsedge_occlusion_after_base, true, "Mirror's Edge",
                    "Occlusion queries issued after the base pass (the whole opaque depth) instead of after the depth "
                    "prepass (occluders only): glows behind doors, cars and crates then read hidden")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace banjo::hot {
template <>
[[gnu::always_inline]] inline bool TryCustomOverride<&n_827306C0::Native>(PPCContext& ctx, uint8_t* base) {
  static const bool on = REXCVAR_GET(mirrorsedge_occlusion_after_base);
  const uint32_t renderer = ctx.r3.u32;
  if (!on || renderer < 0x10000u || renderer > 0xFFFFF000u) return false;
  auto load32 = [base](uint32_t a) {
    uint32_t v;
    std::memcpy(&v, base + a, 4);
    return __builtin_bswap32(v);
  };
  auto store32 = [base](uint32_t a, uint32_t v) {
    v = __builtin_bswap32(v);
    std::memcpy(base + a, &v, 4);
  };
  const uint32_t views = load32(renderer + 68);
  const uint32_t count = std::min<uint32_t>(load32(renderer + 72), 8);  // views of a frame (split screen: 2)
  uint32_t saved[8];
  const bool views_ok = views >= 0x10000u && views + count * 1936u <= 0xFFFFF000u;
  store32(renderer + 172, 1);
  if (views_ok)
    for (uint32_t i = 0; i < count; ++i) {
      saved[i] = load32(views + i * 1936u + 1656);
      store32(views + i * 1936u + 1656, 1);
    }
  n_827306C0::Native(ctx, base);
  if (views_ok)
    for (uint32_t i = 0; i < count; ++i) store32(views + i * 1936u + 1656, saved[i]);
  store32(renderer + 172, 0);
  return true;
}

template <>
[[gnu::always_inline]] inline bool TryCustomOverride<&n_8280D270::Native>(PPCContext& ctx, uint8_t* base) {
  static const bool on = REXCVAR_GET(mirrorsedge_query_instant);
  if (!on || !::me::native::AbOn(72)) return false;
  auto load32 = [base](uint32_t a) {
    uint32_t v;
    std::memcpy(&v, base + a, 4);
    return __builtin_bswap32(v);
  };
  const uint32_t query = ctx.r3.u32;
  const uint8_t flags = base[query + 20];
  if (!(flags & 0x40) || load32(query + 4) != 9) return false;  // not issued, or not an occlusion query
  const uint32_t device = load32(query);
  static const int32_t fixed = REXCVAR_GET(mirrorsedge_query_fixed);
  uint32_t value = fixed >= 0 ? uint32_t(fixed) : (base[device + 10941] & 2) ? 1u : 1000u * load32(query + 148);
  // mirrorsedge_occlusion_real (me/mirrorsedge_occlusion.h): 0 when every primitive of this query was last seen hidden.
  if (const int mode = ::me::occlusion::g_mode.load(std::memory_order_relaxed); mode != 0 && fixed < 0) {
    namespace oc = ::me::occlusion;
    const uint32_t now = uint32_t(g_banjo_game_frames.load(std::memory_order_relaxed));
    const bool hidden = oc::AllHidden(query, now, 8);
    oc::g_answered.fetch_add(1, std::memory_order_relaxed);
    if (hidden) {
      oc::g_answered_zero.fetch_add(1, std::memory_order_relaxed);
      if (mode == 2 && ::me::native::AbOn(73)) value = 0;
    }
    static uint32_t logged = 0;
    if (logged < 12 && (now & 255) == 0) {
      ++logged;
      REXLOG_INFO("[native] real occlusion: GetData query {:08X} record {:08X} frame {} hidden {}", query,
                  load32(query + 0x1C), now, hidden);
    }
  }
  const uint32_t swapped = __builtin_bswap32(value);
  std::memcpy(base + ctx.r4.u32, &swapped, 4);
  base[query + 20] = uint8_t((flags & 0x7F) | 0x80);  // as GetData marks a result it has read
  ctx.r3.u64 = 0;                                       // S_OK
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true, std::memory_order_relaxed))
    REXLOG_INFO("[native] occlusion queries answered at once in GetData (mirrorsedge_query_instant): first {}", value);
  return true;
}
}  // namespace banjo::hot

#include "hot/banjo_hot_bulk_5.inc"
