// mirrorsedge-nx (2026-11-29, runs 161-): real occlusion query results for Unreal's primitive occlusion culling.
//
// Why. The ring answers every occlusion query with a fixed "1000 samples" (me_native_system.cpp OcclusionQuery), so
// Unreal (sub_827AC7A8) never culls a primitive hidden behind another one: the Prologue's city view draws ~2100 draws
// a frame, and with every query answered "0 samples" (run 161, a ceiling only) ~400. The game's render thread costs
// ~11 us a draw and is the frame's limit there.
//
// What. The query's box draws (UE3 batches primitives' bounds into one query, FOcclusionQueryBatcher sub_827AD248)
// are drawn for real inside a Vulkan occlusion query (masseffect_native_targets.cpp; they were skipped as draws that
// write nothing), and the count goes back to the render thread here. The renderer runs a frame or two behind the
// game, so a query's own result is not there when Unreal reads it the next frame (GetData, banjo_hot_shard_5.cpp).
// Instead the render thread keeps, per primitive (the hash of the bounds it batched, banjo_hot_shard_4.cpp), the
// latest result any query that held it got; a query reads "0" only when every primitive in it was last seen hidden
// (and recently), otherwise the ring's own visible count. A primitive that comes out from behind a wall therefore
// shows up a few frames late (the latency of the results), never stays hidden.
//
// Identity of a result. Run 174 numbered issues per record at the batcher and failed at once: the renderer saw more
// query ends per record than batches. Direct3D's Issue(END) (sub_8280CFE8) is where an issue really ends: it ends on
// the record at query + 0x18 + 4 * N, N = the query's tile count (+148; 1, or the tiles of a predicated pass), and the
// tile passes replay those commands, so one issue can reach the renderer as N ends of one record in one frame. Now
// the render thread numbers each Issue(END) per end record (NoteIssueEnd, the keys batched since the query's last
// end go with it), the renderer numbers a record's ends once per decoder frame (OcclusionMark), and an issue's
// results are summed and applied once all N are in. The frames only check it: a record whose result lands outside
// kLagMin..kLagMax frames of its issue has lost step and is never credited again (it stays "visible").
// mirrorsedge_occlusion_real: 0 = off (as before), 1 = the GPU results are made and counted but Unreal still reads
// "visible" (a measurement), 2 = Unreal reads them. In-run A/B target 73 (the off half: Unreal reads "visible").
#pragma once
#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <rex/logging.h>

namespace me::occlusion {

// One query issue's GPU result.
struct Result {
  uint32_t record;   // the query's first tile record, end struct (address & 0x1FFFFFFF)
  uint32_t frame;    // the decoder's Swap count when the ZPD was decoded
  uint32_t seq;      // the how-manyth frame with an EVENT_WRITE_ZPD end of this record the decoder saw (from 1)
  uint32_t samples;  // samples that passed (Vulkan occlusion query, not precise: 0 or more)
  uint32_t draws;    // draws counted inside the begin/end pair
};

// 0 / 1 / 2 as mirrorsedge_occlusion_real; set at start-up by the renderer (the cvar lives in me_native_system.cpp).
inline std::atomic<int> g_mode{0};
// mirrorsedge_occlusion_margin_pct / _units (set with g_mode): each query box is tested at extent * scale + units.
inline float g_margin_scale = 1.0f, g_margin_units = 0.0f;
// mirrorsedge_occlusion_margin_depth_pct (2026-11-30, owner: "objects popping in front of me"): plus this fraction of
// the box's distance beyond the near plane, on every axis. A result is 3-6 frames old when Unreal reads it, and what an
// occluder's edge uncovers in that time is an angle, so a far box needs a wider margin than a near one.
inline float g_margin_depth = 0.0f;
// Boxes whose largest half-extent is at most this are tested as they are (no margin): lights, glows and flare sources,
// which the margin made bigger than the car or crate in front of them (owner, build 197: "cop lights and some object
// lights still visible behind objects"). Popping a few frames late is harmless at that size.
inline float g_exact_units = 0.0f;
inline std::atomic<uint64_t> g_exact{0};
// Boxes whose margin the near plane cut to less than half (long objects reaching toward the camera): never culled.
// With almost no margin, the results' 3-6 frames of delay culled them while on screen, more or less as the camera
// turned (owner, build 197: "some long objects may pop in and out as camera moves").
inline std::atomic<uint64_t> g_near_kept{0};
// mirrorsedge_occlusion_big_units / _small_units (2026-11-30, owner: "can you not occlude big objects like buildings?
// don't occlude light"): a primitive whose largest half-extent is at least `big` or at most `small` never reads
// hidden (key 0 in its query's batch). Lights, glows and flare sources have no class check here: small boxes stand in.
inline float g_big_units = 0.0f, g_small_units = 0.0f;
inline std::atomic<uint64_t> g_exempt_big{0}, g_exempt_small{0};
// The view of the occlusion pass running now (sub_827AC7A8's r5, banjo_hot_shard_9.cpp; render thread only): its
// near plane bounds how far a box may grow (Widen).
inline uint32_t g_view = 0;

// Results, from the thread that reads the GPU's work (targets' slot completion) to the render thread.
inline std::mutex g_lock;
inline std::vector<Result> g_results;
inline std::atomic<uint64_t> g_pushed{0}, g_dropped{0};

inline void Push(const Result& r) {
  std::lock_guard<std::mutex> l(g_lock);
  if (g_results.size() >= 65536) {  // the render thread stopped reading (menus): keep the newest
    g_dropped.fetch_add(g_results.size(), std::memory_order_relaxed);
    g_results.clear();
  }
  g_results.push_back(r);
  g_pushed.fetch_add(1, std::memory_order_relaxed);
}

inline void Drain(std::vector<Result>& out) {
  std::lock_guard<std::mutex> l(g_lock);
  out.swap(g_results);
  g_results.clear();
}

// Counters for the 10-s report (render thread side and renderer side).
inline std::atomic<uint64_t> g_issues{0}, g_matched{0}, g_unmatched{0}, g_zero{0}, g_answered_zero{0},
    g_answered{0}, g_pairs{0}, g_pairs_no_draw{0}, g_pairs_split{0}, g_no_room{0};
// Why a result found no issue: its record never ended by Issue, its issue already past the history, or its record out
// of step (g_desynced records). g_no_record: Issue(END)s without a record; g_tiled: issues with N > 1; g_applied /
// g_incomplete: issues whose N results all came / only some came before the history moved past them.
inline std::atomic<uint64_t> g_unmatched_record{0}, g_unmatched_old{0}, g_unmatched_other{0};
inline std::atomic<uint64_t> g_desynced{0}, g_no_record{0}, g_tiled{0}, g_applied{0}, g_incomplete{0};
// Ends the ring executor recognised by address because their sentinel was already gone (me_native_system.cpp).
inline std::atomic<uint64_t> g_end_unmarked{0};
// Frames from an issue to its result (decoder Swap count - render thread frame), for the matched ones: index lag + 4.
constexpr int kLagMin = -2, kLagMax = 6;
inline std::atomic<uint64_t> g_lag[16];
// Render frames from an issue to the frame its last result reached the render thread (index, 15 = 15 or more).
inline std::atomic<uint64_t> g_delay[16];

// --- Render thread side (banjo_hot_shard_4.cpp's batcher hook, banjo_hot_shard_5.cpp's GetData) -------------------
// Only the game's render thread runs these (Unreal batches and reads its queries there): no locks.

// The newest kIssues issues of one query object: the frame each ended in, its end record and number, its tile count
// and the primitives (bounds hashes) batched into it; the results come in summed.
struct Issue {
  uint32_t frame = UINT32_MAX, record = 0, seq = 0, tiles = 1, got = 0;
  uint64_t samples = 0;
  std::vector<uint64_t> keys;
};
constexpr uint32_t kIssues = 16;  // was 4 (run 163): a result comes back 3-6 frames after its issue
struct QueryIssues {
  Issue issue[kIssues];
  uint32_t newest = 0;
  std::vector<uint64_t> pending;  // batched since the query's last Issue(END)
};
// What the latest result said about a primitive.
struct Seen {
  uint32_t frame;  // of the issue the result belonged to
  bool zero;
};
inline std::unordered_map<uint32_t, QueryIssues> g_queries;      // query object -> its issues
inline std::unordered_map<uint32_t, uint32_t> g_query_of_record;  // end record (& 0x1FFFFFFF) -> query object
inline std::unordered_map<uint32_t, uint32_t> g_record_ends;      // end record -> Issue(END)s on it
inline std::unordered_map<uint32_t, bool> g_record_lost;          // end record -> out of step with the renderer
inline std::atomic<uint64_t> g_reveals{0};  // hidden -> visible changes (TakeResults)
inline std::unordered_map<uint64_t, Seen> g_seen;                 // bounds hash -> latest result
inline std::vector<Result> g_drained;
inline uint32_t g_drained_frame = UINT32_MAX;

// sub_827AD248 (FOcclusionQueryBatcher::BatchPrimitive) added the primitive with these bounds to `query`'s batch.
inline void NoteBatch(uint32_t query, uint64_t key) { g_queries[query].pending.push_back(key); }

// sub_8280CFE8 (Issue) ended `query` on `record` with `tiles` tile passes in render frame `frame`.
inline void NoteIssueEnd(uint32_t query, uint32_t record, uint32_t tiles, uint32_t frame) {
  QueryIssues& q = g_queries[query];
  Issue& old = q.issue[(q.newest + 1) % kIssues];
  if (old.frame != UINT32_MAX && old.got && old.got < old.tiles) g_incomplete.fetch_add(1, std::memory_order_relaxed);
  q.newest = (q.newest + 1) % kIssues;
  Issue& i = q.issue[q.newest];
  i.frame = frame;
  i.record = record;
  i.seq = ++g_record_ends[record];
  i.tiles = tiles ? tiles : 1;
  i.got = 0;
  i.samples = 0;
  i.keys.swap(q.pending);
  q.pending.clear();
  g_query_of_record[record] = query;
  g_issues.fetch_add(1, std::memory_order_relaxed);
  if (i.tiles > 1) g_tiled.fetch_add(1, std::memory_order_relaxed);
}

// The GPU results that came in, given to the primitives of the issues they belong to (once a frame).
inline void TakeResults(uint32_t now) {
  if (g_drained_frame == now) return;
  g_drained_frame = now;
  Drain(g_drained);
  for (const Result& r : g_drained) {
    const auto qr = g_query_of_record.find(r.record);
    if (qr == g_query_of_record.end()) {
      g_unmatched.fetch_add(1, std::memory_order_relaxed);
      g_unmatched_record.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    bool& lost = g_record_lost[r.record];
    Issue* issue = nullptr;
    if (!lost)
      for (Issue& i : g_queries[qr->second].issue)
        if (i.frame != UINT32_MAX && i.record == r.record && i.seq == r.seq) issue = &i;
    const int32_t lag = issue ? int32_t(r.frame - issue->frame) : 0;
    // A result can only follow its issue: one numbered past the render thread's count means the counts parted too.
    if (!lost && (issue ? lag < kLagMin || lag > kLagMax : int32_t(r.seq - g_record_ends[r.record]) > 0)) {
      lost = true;
      g_desynced.fetch_add(1, std::memory_order_relaxed);
      static uint32_t logged = 0;
      if (logged++ < 12)
        REXLOG_INFO("[native] real occlusion: record {:08X} out of step: result {} (frame {}) vs issue frame {} "
                    "(render frame {}, {} ends)", r.record, r.seq, r.frame, issue ? issue->frame : 0u, now,
                    g_record_ends[r.record]);
      issue = nullptr;
    }
    if (!issue) {
      g_unmatched.fetch_add(1, std::memory_order_relaxed);
      (lost ? g_unmatched_other : g_unmatched_old).fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    g_lag[std::clamp(lag + 4, 0, 15)].fetch_add(1, std::memory_order_relaxed);
    g_matched.fetch_add(1, std::memory_order_relaxed);
    issue->samples += r.samples;
    if (++issue->got != issue->tiles) continue;  // the other tile passes' results still to come
    g_delay[std::clamp(int32_t(now - issue->frame), 0, 15)].fetch_add(1, std::memory_order_relaxed);
    g_applied.fetch_add(1, std::memory_order_relaxed);
    if (!issue->samples) g_zero.fetch_add(1, std::memory_order_relaxed);
    for (uint64_t key : issue->keys) {
      Seen& s = g_seen[key];
      // A primitive last seen hidden that this result finds visible: with no margin it was drawn this late (a pop,
      // at most: its box can show before its mesh does).
      if (s.frame && s.zero && issue->samples && int32_t(issue->frame - s.frame) > 0)
        g_reveals.fetch_add(1, std::memory_order_relaxed);
      if (s.frame == 0 || int32_t(issue->frame - s.frame) > 0) s = {issue->frame, issue->samples == 0};
      else if (s.frame == issue->frame) s.zero = s.zero && issue->samples == 0;  // in two queries: visible wins
    }
  }
  g_drained.clear();
  if (g_seen.size() > 200000) g_seen.clear();  // a level change: start over
}

// GetData of `query`: true when every primitive of its latest issue was last seen hidden, by a result of the last
// `age` frames.
inline bool AllHidden(uint32_t query, uint32_t now, uint32_t age) {
  TakeResults(now);
  const auto qq = g_queries.find(query);
  if (qq == g_queries.end()) return false;
  const Issue& latest = qq->second.issue[qq->second.newest];
  if (latest.keys.empty() || int32_t(now - latest.frame) > 2 || g_record_lost[latest.record]) return false;
  for (uint64_t key : latest.keys) {
    if (!key) return false;  // a big or small primitive (Exempt): never hidden
    const auto s = g_seen.find(key);
    if (s == g_seen.end() || !s->second.zero || int32_t(now - s->second.frame) > int32_t(age)) return false;
  }
  return true;
}

// The query box at `bounds` (origin, extent: 6 big-endian floats, the caller's stack copy) grown by the margin, in
// place; `saved` gets the extent back for Restore. sub_827AC7A8 tests a box only when it lies wholly beyond the view's
// near plane (flag at view + 504, plane at +508: normal, W at +520): the camera is then outside it. The grown box
// keeps to that (growth cut to what still fits, 0.99), so the camera never ends up inside a tested box.
inline bool Widen(uint8_t* base, uint32_t bounds, float saved[3], bool* keep, const float motion[3]) {
  const bool moving = motion[0] > 0.0f || motion[1] > 0.0f || motion[2] > 0.0f;
  if ((g_margin_scale <= 1.0f && g_margin_units <= 0.0f && g_margin_depth <= 0.0f && !moving) || !g_view) return false;
  auto get = [](const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    v = __builtin_bswap32(v);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
  };
  auto put = [](uint8_t* p, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    v = __builtin_bswap32(v);
    std::memcpy(p, &v, 4);
  };
  uint32_t near_flag;
  std::memcpy(&near_flag, base + g_view + 504, 4);
  if (!near_flag) return false;  // no near plane to keep the camera out: the game's own box
  const uint8_t* b = base + bounds;
  float o[3], e[3], n[3], grown[3];
  for (int i = 0; i < 3; ++i) {
    o[i] = get(b + 4 * i);
    e[i] = get(b + 12 + 4 * i);
    n[i] = get(base + g_view + 508 + 4 * i);
  }
  const float w = get(base + g_view + 520);
  const float room = w - (n[0] * o[0] + n[1] * o[1] + n[2] * o[2]);
  const float n_len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  const float by_depth = room > 0.0f && n_len > 0.0f ? g_margin_depth * room / n_len : 0.0f;
  const bool exact = std::max({e[0], e[1], e[2]}) <= g_exact_units;  // a light or glow: only its motion
  if (exact) {
    g_exact.fetch_add(1, std::memory_order_relaxed);
    if (!moving) return false;
  }
  float s0 = 0, s1 = 0;
  for (int i = 0; i < 3; ++i) {
    if (!(e[i] >= 0.0f && e[i] < 1e9f)) return false;  // NaN or junk: leave it
    grown[i] = (exact ? e[i] : e[i] * g_margin_scale + g_margin_units + by_depth) + motion[i];
    s0 += std::fabs(n[i] * e[i]);
    s1 += std::fabs(n[i] * grown[i]);
  }
  if (!(s0 < room)) return false;  // the game would not test it anyway
  const float t = s1 > room ? 0.99f * (room - s0) / (s1 - s0) : 1.0f;
  if (t < 0.5f) {
    *keep = true;
    g_near_kept.fetch_add(1, std::memory_order_relaxed);
  }
  for (int i = 0; i < 3; ++i) {
    saved[i] = e[i];
    put(base + bounds + 12 + 4 * i, e[i] + t * (grown[i] - e[i]));
  }
  return true;
}

inline void Restore(uint8_t* base, uint32_t bounds, const float saved[3]) {
  for (int i = 0; i < 3; ++i) {
    uint32_t v;
    std::memcpy(&v, &saved[i], 4);
    v = __builtin_bswap32(v);
    std::memcpy(base + bounds + 12 + 4 * i, &v, 4);
  }
}

// The box at `bounds` (6 big-endian floats: origin, extent) is one that never reads hidden (g_big_units, g_small_units).
inline bool Exempt(const uint8_t* bounds) {
  float largest = 0.0f;
  for (int i = 0; i < 3; ++i) {
    uint32_t v;
    std::memcpy(&v, bounds + 12 + 4 * i, 4);
    v = __builtin_bswap32(v);
    float f;
    std::memcpy(&f, &v, 4);
    if (!(f >= 0.0f)) return false;
    largest = std::max(largest, f);
  }
  if (g_big_units > 0.0f && largest >= g_big_units) {
    g_exempt_big.fetch_add(1, std::memory_order_relaxed);
    return true;
  }
  if (g_small_units > 0.0f && largest <= g_small_units) {
    g_exempt_small.fetch_add(1, std::memory_order_relaxed);
    return true;
  }
  return false;
}

// The key of a primitive that InitViews (sub_827AC7A8) batched: its FPrimitiveSceneInfo (the caller's r23, whose
// bounds at +16 it copied into the query box), so a moving one keeps its key. Keyed by the bounds alone (BoundsKey), a
// moving car's box was a new key every frame and never read hidden: its siren glowed through the closed loading doors
// of Stormdrain's yard with every margin 0 (2026-12-01, the owner's report of builds 197-199). 0 when `info` is not
// that primitive (another caller of the batcher): the bounds key then. Even, so never equal to a BoundsKey (odd).
inline std::atomic<uint64_t> g_keyed_info{0}, g_keyed_bounds{0};
inline uint64_t InfoKey(const uint8_t* base, uint32_t info, const uint8_t* bounds) {
  if (info < 0x10000u || info > 0xFFFFFF00u || std::memcmp(base + info + 16, bounds, 12) != 0) {
    g_keyed_bounds.fetch_add(1, std::memory_order_relaxed);
    return 0;
  }
  g_keyed_info.fetch_add(1, std::memory_order_relaxed);
  return uint64_t(info) << 8;
}

// Motion margin. Keyed by primitive, a moving one can now read hidden, and its result is ~4 frames old when Unreal
// reads it (the GetData lag): a character running out from behind a corner would show up that late. Its query box is
// grown on each axis by how far it moved over the last frame times kMotionLead (the lag plus one), at most
// kMotionCap: a car driving along behind a wall stays hidden, one about to come round the corner reads visible in time.
constexpr float kMotionLead = 5.0f, kMotionCap = 400.0f;
struct Track {
  float o[3], d[3];
  uint32_t frame;
};
inline std::unordered_map<uint32_t, Track> g_tracks;  // scene info -> its box origin in the last frame it was batched
inline std::atomic<uint64_t> g_moving{0};
inline void Motion(uint32_t info, const uint8_t* bounds, uint32_t frame, float out[3]) {
  if (g_tracks.size() > 100000) g_tracks.clear();  // a level change
  float o[3];
  for (int i = 0; i < 3; ++i) {
    uint32_t v;
    std::memcpy(&v, bounds + 4 * i, 4);
    v = __builtin_bswap32(v);
    std::memcpy(&o[i], &v, 4);
  }
  auto [it, fresh] = g_tracks.try_emplace(info, Track{{o[0], o[1], o[2]}, {0, 0, 0}, frame});
  Track& t = it->second;
  if (!fresh && t.frame != frame) {  // a second batch in the same frame (another view) keeps the frame's motion
    const uint32_t gap = frame - t.frame;
    for (int i = 0; i < 3; ++i) t.d[i] = gap <= 3 ? (o[i] - t.o[i]) / float(gap) : 0.0f;
    for (int i = 0; i < 3; ++i) t.o[i] = o[i];
    t.frame = frame;
  }
  bool moved = false;
  for (int i = 0; i < 3; ++i) {
    const float m = std::fabs(t.d[i]) * kMotionLead;
    out[i] = m < kMotionCap ? m : kMotionCap;  // also NaN -> the cap
    moved = moved || out[i] > 0.0f;
  }
  if (moved) g_moving.fetch_add(1, std::memory_order_relaxed);
}

inline uint64_t BoundsKey(const uint8_t* bounds) {  // the 24 bytes of origin and extent, as stored
  uint64_t h = 0x9E3779B97F4A7C15ull;
  for (int i = 0; i < 24; i += 4) {
    uint32_t w;
    std::memcpy(&w, bounds + i, 4);
    h = (h ^ w) * 0xFF51AFD7ED558CCDull;
    h ^= h >> 32;
  }
  return h | 1;
}

}  // namespace me::occlusion
