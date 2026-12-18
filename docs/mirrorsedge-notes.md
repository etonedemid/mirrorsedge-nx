# mirrorsedge-nx notes

Mirror's Edge (Xbox 360, title 45410850, media ID 426CA5A2, PAL Games-on-Demand copy, xex 0.0.0.3 of 2008-09-29),
ported from renut_nx_ultimate_base (Beautiful Katamari's game layer as checked in). Work on a Linux host (Arch).

## Inputs

- Game: `~/Desktop/45410850/00007000/4B81076A6A34F94AE3EC` (GOD / SVOD, XSF layout, data block offset 0),
  extracted with `../tools/god_extract.py` into `../game` (1511 files, 5.9 GB); `app/assets` is a symlink to it.
- DLC: `~/Desktop/45410850/00000002/FD49...` (STFS LIVE, marketplace content), not extracted yet
  (`tools/stfs_extract.py` reads it).
- Function boundaries: GaetanVigner/MirrorsEdgeRewrite's `config/overrides.toml` and
  `config/discovered-functions.toml` (made for the USA disc on ReXGlue 0.10.0, the base SDK's version) as
  `app/overrides.toml` and `app/config/renut_funcs.toml`. The codegen accepted all of them on this PAL xex.
- D3D device layout: Any360's `titles/mirrorsedge/d3d_layout.json` (BSD-3). The D3D runtime is at
  0x827FE000-0x82821300. Fields sit a few bytes from Katamari's (surfaces +12440 against +12432, tiled surfaces
  +12728 against +12720), so the XDK is close to 2.0.5632 but not the same: d3d.h needs this game's layout before
  Renut's delta paths are trusted.

## Decisions

- Codegen: only the base's audit-free keys. `non_volatile_as_local`, `elide_lr_stores`, `non_argument_as_local`
  are off until `tools/read_before_write.py` and `tools/non_argument_audit.py` have been run on this game.
  No setjmp / longjmp addresses yet. Result: 54,344 functions, 206 files; `post_codegen.py` ran clean.
- Katamari's address lists emptied: `app/src/cpu/hot/{localized,localized_bulk,hand}.txt`. Its WMV player hooks
  (`src/cpu/katamari_wmv_ffmpeg.cpp`) left out of the build. Originals kept in `../keep-katamari/`.
- Renut's 323 D3D hooks are at Katamari's addresses: built with `-DKATAMARI_RENUT_HOOKS=OFF`, so none is
  registered (they would replace unrelated Mirror's Edge functions). The widescreen and ring-wait hooks are compiled
  out by `KATAMARI_BANJO_ADDRESS_HOOKS` (never defined).
- Shader package: empty (`tools/switch_shaders.sh`, the Linux form of `switch_shaders.ps1`;
  `deko3d_shader_package.py` now writes an empty package with a warning). The xex holds no shader container: UE3
  keeps them in the LZX-compressed cooked packages, to be harvested before Renut can draw.
- NRO: "Mirror's Edge", SD folder `sdmc:/switch/mirrorsedge-nx/` with `game_root/` beside the NRO, player settings
  in `mirrorsedge.toml`. No icon.

## Linux host tools (the base's scripts are Windows batch / PowerShell)

- `rexglue`: `cmake -S sdk -B ../out/host` with clang, target `rexglue` (sdk/out/linux-amd64/rexglue).
- Codegen: `cd app && REXGLUE_DUMP_IMAGE=../out/renut_image.bin ../sdk/out/linux-amd64/rexglue codegen renut_manifest.toml`,
  then `python3 tools/post_codegen.py`.
- deko3d tools: system `spirv-cross`, `uam` built from `app/thirdparty/uam` into `out/deko3d_tools/uam-build`.
- XenosRecomp: `out/xenos_recomp` (standalone, DXIL off), with Arch's `directx-shader-compiler` linked into
  `app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin/{bin,lib}/x64`.
- Switch configure: see `tools/build_switch.sh`.

## State and what is missing

1. Two NROs build:
   - `app/out/switch-nvk/renut.nro` (91 MB, the one staged in `../sd/switch/mirrorsedge-nx/`): NVK linked
     (Mesa for Horizon from nfscarbon-nx's `tools/build_mesa_wsl.sh`, in `../dl/nfscarbon/out/mesa-sdk`), built with
     `BUILD_DIR=app/out/switch-nvk NVK_SDK=<mesa-sdk> bash tools/build_switch.sh`. The compiled-in defaults
     (`app/katamari_switch_defaults.toml`) pick the SDK's emulated Xenos GPU: `gpu_plugin = "xenos"`,
     `banjo_renderer = "emulated"`, and `log_level = "info"` with the file log on for the first boots.
   - `app/out/switch/renut.nro` (77 MB): deko3d only. Renut is its only renderer and no hook feeds it: no picture.
2. Console run 1 (2026-11-28, logs in `../console-logs/run1`): boots, mounts the disc, plays the startup movie's
   audio, about 18 fps with 2-3 draws a frame, but no picture. Every `vkAcquireNextImageKHR` failed: the base's
   `banjo_async_present` (on by default, made for deko3d) dequeues the next window buffer ahead from the wrapped
   `nwindowQueueBuffer`, and NVK's WSI never takes it, so the window's one slot stays taken. At 27 s the NVK channel
   hung (nvservices 0xD5C on every kickoff). Fix: `banjo_async_present = false` (compiled-in defaults, needs a rebuild;
   set in the SD's `mirrorsedge.toml` until then).
3. Console run 2 (two boots, `../console-logs/run2`): the intro shows. The GPU channel still stops draining at the
   same point both times (about 28 s, right after the first 3D scene's ~80 pipelines; no GPU fault reported, so a
   draw that never ends). Test 3: no geometry shaders (`vulkan_force_expand_rectangle_lists_in_vs`,
   `vulkan_force_expand_point_sprites_in_vs`, `vulkan_force_convert_quad_lists_to_triangle_lists`) and
   `dump_shaders = "/switch/mirrorsedge-nx/shader_dump"`, in the SD's toml only.
4. Console run 3 (`../console-logs/run3`): same hang at the same time, so not the geometry shaders (and the SDK's
   rectangle-list VS expansion is broken: invalid SPIR-V, an int stored into a float; keep those keys off). Of the 52
   shaders dumped, only pixel shader 40594EFDD6D11177 has flow control (`loop i31`, a texture fetch per iteration), and
   its pipeline is made 1.6-2.3 s before the hang in all four boots. New diagnostic keys (rebuilt NRO):
   `gpu_skip_shaders` (sdk/src/graphics/vulkan/command_processor.cpp, drops draws with the listed ucode hashes) and
   `switch_env` (app/src/katamari_keys.cpp, NAME=VALUE;... set before the Vulkan device, e.g. `NAK_DEBUG=serial`).
   Test 4: `gpu_skip_shaders = "40594EFDD6D11177"`.
5. Console runs 4-10 (2026-11-28, driven with switch-debug's nxdbg.py and sphaira's FTP server;
   `../console-logs/me_test.sh <label> <first> <last>` skips lines first..last of `../console-logs/menu_shaders.txt`,
   the 45 shaders first made in the menu scene). Still hung: the looping pixel shader skipped (run 4),
   `vulkan_depth_no_zcull = true` (run 5, new key: depth targets get TRANSFER_DST, which keeps NVK's ZCULL off),
   `switch_env = "NAK_DEBUG=serial"` (run 6). No hang with all 45 skipped (run 7), with lines 1-22 (run 8) and 1-11
   (run 9); a hang with only 10-11 (VS BB3F508E6F24BEBE, PS 28799F62BAF0CB83, both straight-line code) skipped
   (run 10). So the draw that never ends uses a shader on lines 1-9; not finished, as the goal moved to a native
   renderer (below).
6. The renderers this tree has, for Mirror's Edge:
   - `banjo_renderer = "renut"`: Renut's Direct3D-level renderer (deko3d on the Switch), about 320 hooks at Direct3D
     functions. Mirror's Edge's XDK is 2.0.7645 (the xex's static libraries) with the LTCG Direct3D (D3D9LTCG): the
     base's signature tables (2.0.5632, 2.0.6534) give only leads (181 of 326), and the library's link order is not
     Katamari's (the state functions come first), so the hooks must be placed by hand. The 222 state hooks come from
     the state tables: render states at 0x83090538 (101 records {getter, setter, default}; records 0-9 the shared
     stubs 0x8276A158 / 0x82550298, as Renut's RsNone 0-9; ZEnable 1, ZFunc 3, BlendFactor 0xFFFFFFFF in Renut's
     order), sampler states at 0x830909F8 (20). tools/me_d3d_window.py lists candidates.
   - `masseffect_renderer_native = true` (with `banjo_renderer = "emulated"`): masseffect-nx's PM4-ring renderer on
     Vulkan (NVK), written for Mass Effect, also Unreal Engine 3. It identifies shaders from the ring's microcode
     (banjo_no_draw_pairing on), loads `banjo_shaders.mesp` next to the NRO, and needs only a few hooks, now in
     `app/src/me/mirrorsedge_native_hooks.cpp`: the draw-time shader load sub_82817158 (the only reader of the bound
     VS at device+12696 and PS at +12692; the VS object's container at +872, as NoteShaderObject expects),
     DrawVertices sub_82805338 (DRAW_INDX 0xC0012201, auto index), DrawIndexedVertices sub_82805728 (LTCG dropped
     BaseVertexIndex: r5 is never read), DrawVerticesUP sub_82804DD0, Swap sub_82814DA8 (the only VdSwap caller;
     the hook prints `[frames] ... fps` every 10 s). NoteDrawCall now takes the device from r3 (Mass Effect's device
     address 0x4004B000 and offsets +12416 / +12412 were written in).
   - Shaders for either: inside the LZX-compressed cooked packages (no shader cache file); shaders/tools/
     ue3_shader_scan.cpp is masseffect-nx's scanner (LZO only).
7. The console ran overclocked in these runs (the owner's sys-clk, read off its overlay): CPU 1785 MHz, GPU 844.8 MHz.
   Stock is CPU 1020 MHz and GPU 460.8 MHz handheld at most (the app's own apm request, banjo_gpu_boost) or 768 MHz
   docked.
8. Console run 11 (`../console-logs/run11`, owner OC clocks): the native renderer with no shader library. Boots, no
   fault, and the game's own loop runs at 30.00 fps steady from 30 s on (the `[frames]` line). The CPU profile
   (`tools/switch-cpu-profile.py <log> --elf app/out/switch-nvk/renut`) shows the render thread (XT@82385C28) asleep
   84% of the time inside Swap (sub_82814DA8 -> sub_82813C40 -> sub_827FF5D0, the wait for the GPU) and the main
   thread asleep 72%: with nothing drawn the game has a large CPU margin.
9. Shader library (harvested by a subagent): UE3 packages here are LZO1X (COMPRESS_LZO), not LZX. 1457 packages
   unpacked, 23287 unique shader containers (639 vertex, 22648 pixel) from 700 packages; 23245 packed into
   `out/shaders/banjo_shaders.mesp` (489 MB) + `.idx` (30 MB). The 42 misses are vertex shaders with a duplicate
   input semantic (a translator fault). Console vertex shaders differ from the packaged ones only in the vfetch
   slots (D3D patches the vertex declaration in at bind time).
10. Console run 12 (`../console-logs/run12/renut_014.log`, owner OC clocks): the library loads (index only, 558 ms),
    the screen shows black with a white flash, about 23 fps, 133 draws per Swap, GPU 40.7 ms per Swap of which
    ~22 ms is EDRAM emulation (alias 13.5, import 6.3, export 2.1). Almost nothing is identified: 19 loads by code
    against 41963 VS and 2220 PS loads by address and 119324 immediate loads unidentified; 23 of 52 shader objects
    mapped. The missed VS objects have harvested containers of exactly the same virtual/physical sizes, so the
    runtime container differs from the packaged one (the by-header index in BuildVirtualIndex hashes the whole
    virtual part: a field the newer D3D writes at run time breaks it). Run 13 dumps them (`banjo_shader_misses`,
    `switch_env = "MASSEFFECT_SHADER_MISSING=..."`, `../console-logs/block_native3.txt`).
    The console sleeps a minute or two after the last real button press (nxdbg's input does not keep it awake),
    which drops it off the network mid-run.
11. Why run 12 drew almost nothing (offline, 2026-11-28):
    - Game vertex shaders do identify: the library's masked-fetch matcher plus the swizzle fallback ("VS nN identified
      with destination swizzles patched by D3D"). Run 3's console dumps (`../console-logs/run3/shader_dump`, the
      `.ucode.bin.*` files are little-endian) differ from their harvested containers only in fetch words (swizzle,
      format, stride, offset, mini fetch).
    - The hottest unresolved pairs are Direct3D's built-in shaders, loaded with IM_LOAD_IMMEDIATE from bare microcode
      arrays in the xex (no containers, unlike Mass Effect's D3D): VS E35EA97ADB2AB935 (24 words, 0x820F9FE8),
      VS 6D38CFA50AA12E5F (27 words, 0x820F9F78), PS D40DC7FFE00E211A (9 words, 0x820F4ADC: colour 0 = interpolator
      0, the colour fill behind Clear), about 136000 draws dropped in run 12. Wrapped with tools/wrap_discovered.py
      (templates vs_263c03f21efe6a4e / ps_3b29e233c3a98336, empty constant tables) and added with
      `me_pack_shaders --replace`: `out/shaders_d3d/lib/banjo_shaders.mesp` (+ .idx), 23249 shaders.
    - GPU per Swap in steady state 43.5 ms (owner OC GPU 844.8 MHz) = the frame time: EDRAM alias 19.0, import 8.8,
      export 3.0, scene 7.7, scene_no_z 2.7, copies 1.5. The transfers reinterpret one 1280x1280 region between
      format 0 (8888) and 3 (7e3) every frame: the clears go through an 8888 view, and the redirected-clear path
      (masseffect_native_edram4_redirected_clear, needs the draw identified) never ran (0 redirected).
    - The ring thread's "36.5 ms of work per Swap" (183 us per draw) is mostly waiting on the GPU: the timed
      substages add up to about 25 us per draw.
12. Console runs 13-16 (`../console-logs/run13` .. `run16`, owner OC clocks, `switch_no_auto_sleep = true`):
    - This D3D (XDK 2.0.7645) sets bit 0x40 of a created shader container's first word (0x102A1141, packaged
      0x102A1101): 23 of the 26 unidentified objects differed in that bit only. NoteShaderObject clears it before
      IdentifyContainer (mapped objects 23 -> 45, PS loads by address unidentified -> 0). Three runtime-only
      containers added: `out/shaders_rt/lib` (23252).
    - D3D also permutes vertex fetch instructions (vs_7bae, vs_302b) and prunes VS exports when no PS is bound
      (vs_ad9f: C80F8002/E2000000 -> C8000000/02000000), which the matchers do not allow; the 5 raw VS misses are
      wrapped register-linked in `out/shaders_vs/lib` (23257).
    - The "picture" of runs 13/15 was the attract video (2 draws per Swap); the real-time title scene before it is
      black at 185 draws per Swap, GPU ~44 ms (export 13.2, import 8.8, alias 8.6, scene 7.8, scene_no_z 2.7).
    - `masseffect_native_depth_samples_x = false` (run 14, 29.5 fps) is not valid: it drops the D400 -> C400
      transfer and the frame is black.
13. Why the title scene is black (run 16's frame trace, `banjo_trace_frame_s = 60`): the scene itself draws (depth
    prepass GEQUAL, base pass, 2x MSAA predicated tiles, all identified), but every draw into a k_16_16_16_16
    target was rejected (cause 105, render target format not supported): the bloom chain (322x182) and the eye
    adaptation (32x8 -> 1x1 exposure at 1F5F1000). The tonemap (ps_a038c50b12eccd81) multiplies the scene by
    ExposureTexture * 64 from a texture nothing wrote. The game uses these targets as [0,1] storage (downsample
    writes * 1/64, adaptation decodes * 64 and encodes * 1/64, tonemap decodes * 64; unsigned fetches, no
    exp_adjust), so k_16_16 / k_16_16_16_16 now map to R16G16(B16A16)_UNORM, the resolved texture's own format
    (me_formats_color.h). Still missing in that frame: 13 draws with unidentified VS (11 of them the UI before
    the front-buffer resolve), one REJ108 rectangle (rectangle VS interface) and the post pass after it.
14. Console runs 17-24 (2026-11-28; clocks from the overlay of each screenshot; "stock" = GPU 460.8 MHz):
    - Run 17 (OC): the title renders (item 13's fix), 20.9 fps. Run 19 (stock): title 11.7 fps, GPU 85.5 ms per
      Swap (EDRAM 55.3). The OC profile was removed after run 17 (console-logs/sysclk).
    - The game caps itself at 30 fps with D3D's present interval 2 (sub_82814688, the flip enqueue);
      `mirrorsedge_present_interval = 1` overrides it (mirrorsedge_native_hooks.cpp; run 20 logs "game present
      interval 2 (mirrorsedge_present_interval 1)"). Not yet seen above 30: the GPU is far slower than that.
    - Run 20 (stock, in-game): lit surfaces black. About 1M VS identity mismatches a minute, all
      unrepresentable-fetch-swizzle: D3D reorders the declared vertex fetches at bind time (per stream, so a full
      fetch leads its vfetch_mini) and the gate compared them slot by slot. VertexShaderIdentityMatchesPermuted
      (me_vertex_fetch_selection.h, host check tools/checks/vs_fetch_permutation_check.cpp) accepts a contiguous
      run of declared fetches matched one to one by SelectVertexFetch. Run 21: 0 mismatches, the picture is right;
      in-game 5.9 fps, GPU 171.5 ms per Swap (alias 43.5, import 30.0, export 24.2, import9 21.0, scene 35.0).
    - Run 23's in-game frame trace (START and the menus driven with nxdbg: Switch B is the game's A): after the 2x
      scene, a full-screen rectangle (VS n15624 vs_racf6298febe9adf1, PS n10919) restores the scene depth into the
      1x depth view from a texture. It was REJ108: ExpandRectangleShader refused every VS with a VertexIndex input,
      which every recompiled VS declares (r0 = SV_VertexID). Without it each 1x lighting draw pulled its scissor's
      depth tiles from the 2x view, row by row, 9 passes each (147 + 34 imports per frame). The expansion now turns
      that input Private and stores rectangle * 3 + corner before each call (host check
      tools/checks/rect_expand_check.cpp: 308 of 400 library VS expand, all pass spirv-val).
    - Run 24: no REJ108; in-game 8.4-9.4 fps at stock, 10.0-10.5 fps and GPU 100 ms per Swap at the owner's GPU
      614.4 MHz (scene 36.1, export 18.4, alias 15.1, import 10.1, gap 7.2, scene_no_z 6.1, import9 0.6).
    - Still per frame: the depth clear (D000 1280x720 g1 view) is not redirected (it returns without a trace line)
      and the 2x view imports 1440 tiles (1 pass); 2 depth exports cost 18 ms. The clear consumer is now the FIRST
      view to pull a clear's tiles (it was the last).
    - Run 25 (GPU 614.4, the owner's OC): 11.2-11.4 fps in-game (10.4 in run 24), GPU 87.6 ms per Swap (export
      14.1, alias 9.8). The full-screen lighting quad (VS n13038, PS n4697: no blend, writes all of C2D0) was
      "extent not proven: fetch-format": its texcoord fetches are packed, so it pulled 720 tiles (a depth export
      from D000 and an alias from C400) into C2D0 every frame. The extent estimator now treats other vertex formats
      as opaque (their components undefined, so a position that reads them is still rejected).
    - Run 25 traced the two silent clears: both "owner rect outside it". The frame-start depth clear (D000 4x
      alias, 1440 tiles) and Direct3D's color clear of the 2x scene target C400 (drawn depth-only through the D400
      4x alias, 1024 tiles a tile pass) cover tiles no view's image holds whole (a 1x 1280-pitch depth view is
      1280 rows, 1280 tiles). Their learned consumers (the 2x D000 view, C400; single-sample host images) could
      take them, but a consumer was only learned from a redirected clear's stamps. A declined clear's own draw now
      stamps the tiles it takes (edram4_pending_clear_site_), so the consumer is learned the same way. Run 26 showed
      no change: the stamps were set at PrepareDraw, but a drawn depth clear publishes after the draw (Draw's
      post-draw PublishEDRAM4), so the site now rides to that publish.
    - Run 27 (GPU 614.4): both clears go straight into their learned consumers (1024 tiles into C400, 1440 into
      the 2x D000). GPU per Swap: export 14.1 -> 0.0 ms, import 10.2 -> 4.1 ms, but 11.3 fps as before: the GPU
      is now idle 23.8 ms per Swap ("gap") and the ring thread does 86.8 ms of work per Swap (29.9 us per draw,
      2903 draws). The ring thread is the limit now. The scene's two predicated tile passes are half of those
      draws (banjo_gpu_tiles_once never engages here: each tile ends with a color-only and a depth-only clearing
      resolve, and the tile's first drawing draw is Direct3D's clear through the 4x alias).
    - Run 28 (GPU 614.4): 1x MSAA hooks in mirrorsedge_native_hooks.cpp (mirrorsedge_msaa_1x): sub_827FFD60 (the
      bound surface's RB_SURFACE_INFO into the device) makes 2x surfaces 1x, sub_8280C3F0 (BeginTiling) draws the
      two tiles as one (their union). No effect: tools/direct_calls.py had not been run again, so the generated
      code still called __imp__ directly. Run it after adding any REX_HOOK_RAW.
    - Run 29: the hooks engage. 2931 -> 1961 draws per Swap, ring thread 86.5 -> 59 ms per Swap, 10.9 -> 14.1 fps.
      Same run: occlusion queries (EVENT_WRITE_ZPD, about 840 a frame) are no longer synchronization points
      (banjo_ring_sync_queries = false; the sync report now splits by kind: per 10 s about 112,000 queries, 3,000
      fences, 280 interrupts, 140 swaps). Picture: rows 512 on stale (old frames smeared, the arms on top).
    - Run 30: 2x surfaces also made twice as tall (the word at +36, height - 1 in bits 3-17; same EDRAM tiles). Not
      the cause. Run 31: the game resolves each tile itself (sub_82374EA0: SetPredication(tile i), then a color
      and a depth Resolve of rect i of the static table 0x820FDB98, then EndTiling sub_8280C870), so tile 1's
      resolves were predicated out. The union now stays in rect 0 until EndTiling (hooked, restores it): the
      picture is right, 14.3 fps, ring 59 ms per Swap, GPU 70 ms per Swap (13.9 ms of it waiting for the ring).
    - Ring thread profile (run 29): CrcFingerprint 16 %, DrawsVulkanImpl::Draw 16 %, memcpy 6 %. The persistent
      vertex arena reads about 900 blocks a frame again (2.4 GB per 10 s), every one unchanged: 21 fences a frame
      end every proof. Run 32: banjo_ring_vertex_cards proves them by the store cards instead (Renut's PagesClean
      rule; 1 in 64 uses still read and compared, a difference switches it off).
    - Run 32: no difference; 2.2 GB per 10 s no longer fingerprinted (about 280 MB still read), ring thread 59 ->
      52.7 ms per Swap, 14.5 fps. Run 33: the persistent index blocks go through the same proof (CardsFingerprint):
      ring 50.4 ms per Swap (25.8 us per draw), 14.6 fps, no difference, picture right.
    - The limit is now the game's own rendering thread (XT@82385C28, 99 % busy, about 69 ms a frame of recompiled
      code; sub_8278B508, a 2000-instruction function called through a vtable, is 17 % of it). The GPU is about
      56 ms busy a Swap (scene 25.4, EDRAM alias 9.8, import 7.9, scene_no_z 6.3) and the ring 50 ms: 30 fps needs
      all three near 33 ms.
    - The SD's banjo_profiler.log is appended to by every session and switch-cpu-profile.py adds up every report
      by default: profiles before run 34 mixed older builds' samples (symbolized with the wrong ELF), the run 33
      hot list too. me_test.sh now keeps only the last session. Clean run 33: the render thread was 17 % in
      svcSleepThread (55 % of that waiting in Swap for the GPU, 40 % the game's own Sleep), sub_8278B508 10.8 %.
    - Run 34, the 800 hottest functions of run 33 in .text.hot (tools/hot_layout.py): 15.3 fps, render thread
      profile unchanged (sub_8278B508 10.4 %). Kept, small or no gain.
    - Where the GPU's EDRAM time went (the "GPU time by pass" and "top transfer pairs" report lines): import
      7.7 ms a Swap was mostly one 720-tile transfer a frame, D000 4x -> D000 1x. Direct3D clears the scene depth
      through a 4x alias (pitch 640, "msaa 2" in the trace is the register value: 4x) over the 1440 tiles of the
      game's 2x depth, and the redirect into the learned 1x consumer failed ("owner rect outside it"): the 1x
      pitch-1280 depth was 1280 rows, tiles 1280-1439 fell outside it. Alias 9.7 ms is 11 "resolve bias" compute
      copies a frame (FP16 resolves with an exponent bias, about 0.9 ms each). The rest of import: about 55 small
      C400 -> D5A0 transfers a frame (the shadow depth at base 1440 over the scene color).
    - Run 36: the 1x pitch-1280 depth is 1440 rows (GetDepthLookup). The clear is redirected, import 7.7 -> 1.6 ms,
      GPU busy about 56 -> 50 ms a Swap; still 15.1 fps: the GPU now idles 15.8 ms a Swap. The render thread no
      longer waits at all (0.6 % in system calls): it alone sets the frame, about 66 ms. Its profile is a long
      tail: sub_8278B508 18 % (float/VMX math, per-draw shader constants by the look of it), the top 60
      functions 64 %, the D3D runtime (827F0000-8282FFFF) about 17 %. (First run 36 attempt: Atmosphere fatal
      2011-0102 in pcv, 010000000000001A, 17 s after launch on the splash screen, before the changed depth view
      existed; the rerun was fine.)
    - For 30 fps at stock both must halve: render thread 66 -> 33 ms, GPU 50 ms at 614.4 MHz (about 67 at
      460.8) -> 33 ms.
    - The 11 "resolve bias" copies a frame are all the whole 1280x720 scene color (EDRAM 720, 7e3 as RGBA16F) into
      the same texture (129F0000, k_16_16_16_16_FLOAT) times 1/8, a few draws apart. Run 37 drew them on the 3D
      engine (banjo_gpu_resolve_draw's fragment pass with a scale) instead of compute: alias 9.6 -> 0 ms, copies
      2.2 -> 11.7 ms, the same time. Each moves 14.7 MB (8 bytes read + 8 written a pixel) in about 0.86 ms, about
      17 GB/s: memory-bandwidth bound, not engine switches. Reverted. On the 360 the source was on-die EDRAM, nearly
      free. Only copying less helps (the area the draws since the last resolve touched; most draws have no proven
      bounds, so that needs GPU-side dirty tiles), or fewer bytes (a 32-bit host format for 7e3 targets).
    - Run 38: the native report prints each thread's real CPU time ("[native] thread CPU:", the kernel's tick
      counts; the sampling profiler counts a preempted thread as running). The render thread ran only 78.7 % of
      the time with almost no system calls: it waited for a core. With fewer than 6 host cores the guest
      affinities are ignored (XThread::SetActiveCpu) and only the ring is pinned (core 1).
    - Run 39b (config only, same menu inputs as run 38): `switch_thread_cores = "@82385C28=0x4,Main XThread=0x3,
      @82829F18=0x3,@82BA1890=0x3,@8281AB58=0x3,@829CB720=0x3,Audio Worker=0x3,XMA Decoder=0x3,thread=0x3,
      rex::thread::TimerQueue=0x3,GPU VSync=0x3"` (the render thread alone on core 2): 15.15 -> 18.0 fps steady,
      render thread 95.5 % busy, ring 90.5 % (52 ms a Swap, 26.7 us a draw, 1959 draws), GPU 56 ms, gap 5.5 ms.
      All three cores are now about 90-95 % busy. (Run 39 forgot the menu inputs: not comparable.)
    - The generated code already keeps GPRs in locals; VMX registers stay in the context struct. The D3D runtime
      (827F0000-8282FFFF) is about 17 % of the render thread, sub_8278B508 11.5 %, the rest a long tail of engine
      code: no single native gives much.
    - Engine detail ([SystemSettings] of Xe-TdEngine.ini inside TdGame/Config/Xenon/Cooked/Coalesced.ini; the 360
      runs DetailMode 2 with dynamic lights and shadows, decals, distortion, lens flares, bloom, depth of field).
      The game checks every ini against a {name, SHA-1} table in the image (Coalesced.ini's hash at 0x8316002C):
      a modified file gives "Disc Read Error" (run 40). The cvar `mirrorsedge_coalesced_sha1` (40 hex digits) puts
      a test file's SHA-1 there before the main thread starts (RenutApp::OnPostLaunchModule);
      console-logs/coalesced_set.py writes the modified ini. Run 41 (dynamic lights, dynamic and light-environment
      shadows, distortion, lens flares and depth of field off, DetailMode 1): 18.0 -> 20.0 fps steady, draws
      1959 -> 1899 a Swap, ring 45 ms, GPU 50 ms (the 640 and 320 passes and the shadow imports gone), render
      thread still 96.5 %. About 11 %: not the 2x a 40 fps target needs.
    - Neither PGO nor LTO was on in these builds (sasrt-nx's guide: PGO + LTO was its biggest CPU win, render thread
      30.9 -> 24.6 ms). Next: an instrumented build (app/out/switch-pgo-gen, BANJO_PGO=generate), a training
      session in-game, tools/pgo_merge.py into pgo-inplace/, then BANJO_PGO=use with BANJO_SWITCH_LTO=ON.
    - Run 42, the training session (console-logs/pgo_drive.sh: the menu inputs, then running, jumping, turning and
      looking around in the first level until +570 s; the disc's Coalesced.ini): the instrumented NRO ran 9-23 fps
      in-game, about half speed. Draws per Swap follow the view: 500 (sky, close walls) to 2650 (over the city),
      about 25 us a draw on the ring either way; the view measured in runs 33-41 is about 1900-2000, so the heaviest
      views need about 35 % more than it. One stream (pgo/banjo_pgo_1.stream on the SD, 8.6 MB) merged into
      pgo-inplace/ (618 .gcda; tools/pgo_merge.py now finds devkitA64's gcov-tool on Linux; the base's old profile
      moved to pgo-inplace.base/). The console's sysmodule has no `close` command: me_test.sh's HOME, X, A fallback
      closes the game, and a HOME pressed by another script before it reopens the game instead.
    - Clock sweep (2026-11-29, console-logs/sweep_all.sh, sweep1..8; the PGO + LTO NRO of run 42, the disc's
      Coalesced.ini, horizon-oc's [05076EDE2BCC9000] profile per point, the owner's profile restored at the end).
      sweep_point.sh's "steady" figure is wrong when the level loads late (its window then holds loading frames):
      console-logs/sweep_table.py reads the windows by view instead (reference view 1900-2060 draws a Swap).
      Overlay readings at the reference view (console-logs/sweep<N>/hold.jpg):

      | point | CPU MHz / mV | GPU MHz / mV / load | RAM MHz, SoC mV | fps |
      |---|---|---|---|---|
      | 1, owner's (GPU 614 only) | 1017 / 640 | 614 / 570 / 80 % | 1598, 650 | 16.7 |
      | 2 | 1018 / 640 | 461 / 570 / 99 % | 1598, 650 | 16.0 |
      | 3 | 1427 / 765 | 614 / 570 / 99 % | 1598, 650 | 19.4 |
      | 4 | 1785 / 935 | 768 / 590 / 99 % | 1597, 650 | 22.0 |
      | 5 | 1791 / 935 | 845 / 620 / 99 % | 2333, 737 | 27.7 |
      | 6 | 1958 / 1035 | 922 / 640 / 99 % | 2333, 737 | 29.0 |
      | 7 | 1958 / 1035 | 998 / 680 / 96 % | 2333, 737 | 29.3 |

      RAM 2333 is the largest single step (4 -> 5); GPU 998 buys 1 % over 922 for about 22 % more GPU f*V^2. The
      heaviest view (about 2650 draws) runs 27-28 fps at points 6-7, light views (about 450 draws) 36-43.
    - The log's "GPU per Swap" total is not GPU busy time: it follows the frame time at every point (60 ms at the
      owner's clocks, where the overlay shows the GPU 80 % loaded). Use the overlay's load to call a point
      GPU-bound.
    - At the owner's clocks the ring barely waits for the GPU (slot fence waits 10 ms per 10 s). Core 2 is full:
      the game's render thread (XT@82385C28, alone on core 2 by switch_thread_cores) 67 % and the ring's decoder
      thread 32 %: banjo_ring_decoder_core defaults to 2, at a higher priority than the game. Runs 27-41 had no
      decoder at all (banjo_trace_frame_s > 0 keeps the ring in one thread, me_native_system.cpp), so run 39b's
      18.0 fps and the sweep's 16.7 (PGO + LTO, decoder on core 2) are not the same layout.
      Run 44 ("[native] thread CPU", reference view, 15 fps): render thread 66 %, decoder 33 %, both on core 2;
      the executor 60 % on core 1, Main XThread 26 %.
    - The resolve-bias copies of the HDR scene (`masseffect_native_skip_dead_resolves`, off by default): the
      copy runs as vkCmdDispatchIndirect from a host-visible buffer, so a copy that the next one into the same
      address covers before any draw or restore reads it can be turned into a 1x1x1 group after it was recorded
      (NVK pre-Turing reads indirect arguments when the command executes). Run 43 (nvk43.nro, skip on) vs run 44
      (same NRO, skip off): 14.8 vs 14.7 fps at the reference view; 0 copies skipped of about 16 a frame, about a
      third read by a draw, the rest dropped by RestoreContent (v1 dropped every pending copy there).
    - nvk43.nro (the 554 machine copies, no PGO, no LTO) runs 14.7 fps at the reference view where run 42's PGO +
      LTO NRO (no machine copies) ran 16.7.
    - Run 45 (guard.nro: SASRT_HOT_IN_PLACE off, the guard forms in): no DIFFERENCE line, but no
      count either: banjo::hot::Report() was called only from banjo_renut_tuning.cpp, whose report does not run
      with the native renderer, so nothing said whether the guard reached and compared any copy. The native 10 s
      report calls it now (me_native_system.cpp); run 51 repeats the guard with guard2.nro.
    - Run 46 (masseffect_native_stats_per_draw_s = 15, one serialized frame, owner's clocks), reference view: 36 ms of
      draws, category 2 (the scene) 26.3, category 8 (full-screen 720p passes, 1.2-1.5 ns a pixel) 6.3, the 320
      pass 2.6. Its PS n13000 (ps_8fd72873ac26f777: 16 SceneColorTexture and 16 SceneDepthTexture taps, a 4x4
      downsample) is the costliest single draw: 2.4 ms for 57600 pixels, 42 ns a pixel, about five times what its
      bytes (the 720p RGBA16F scene copy and depth once) need at 25.6 GB/s. Not looked into further.
      Shader numbers: tools/shader_numbers.py --containers <folder> needs out/shaders/in_ok plus the 12 containers
      of out/shaders_d3d, shaders_rt and shaders_vs (the console's package has 23257).
    - The ring decoder's core (nvk43.nro, owner's clocks, reference view, steady windows):

      | run | layout | fps | render thread | ring threads | Main XThread |
      |---|---|---|---|---|---|
      | 44 | decoder on core 2 (the default) | 14.7-15.0 | 66 % | executor 60 % (core 1), decoder 33 % (core 2) | 26 % |
      | 47 | banjo_ring_decoder_core = 0 | 17.2-17.6 | 80 % | executor 70 %, decoder 38 % (core 0) | 33 % |
      | 48 | banjo_ring_decoder = false | 18.6-19.0 | 87 % | one ring thread 95 % (core 1) | 35 % |

      With the decoder on core 2 it took a third of the render thread's core (it runs at 0x2C, above the game's
      threads). On core 0 it fills cores 0-1 (about 192 % of 200 %) and the render thread waits for the ring. One
      ring thread does the same work with less hand-over: 52 ms a Swap (26.6 us a draw, 1950 draws) at 19 fps, so
      the ring is the limit now. Heavy view (about 2650 draws) 18.4 -> 19.5 -> 20.7 fps; light views unchanged
      (24 fps, GPU-bound at 614 MHz). The owner's toml takes banjo_ring_decoder = false.
    - Run 49 (nvk49.nro, the skip with exact accounting): still 0 skipped. Of about 11 bias copies a frame, 3 are
      read by a draw, none by a render target restore, and 8 end with a copy into the same address that covers
      only part of them or comes from another image (or the submission ends first): the scene's resolves are
      pieces, not repeats. masseffect_native_skip_dead_resolves stays off (it can go).
    - Runs 45 and 51 (the guard NRO) checked nothing: the compiled-in Switch defaults
      (app/katamari_switch_defaults.toml) set banjo_hot_guard_calls = banjo_hot_guard_period = 0, so every hook is
      direct ("504 reached, 504 on (504 direct, no guard)", 0 compared). A guard run needs both keys in the toml
      (console-logs/block_guard.txt: 64 and 4096): run 57.
    - Run 50, PGO training for the tree with the 554 machine copies (pgo_gen2.nro, ring decoder off, owner's clocks,
      pgo_drive.sh's inputs for 600 s): pgo/banjo_pgo_2.stream (8.7 MB) merged into a new pgo-inplace/ (618 .gcda;
      run 42's profile moved to pgo-inplace.run42/), then app/out/switch-pgo-use built clean (8 min, no profile
      mismatch): console-logs/pgo_use2.nro.
    - pgo_use2.nro with the ring as one thread (runs 52-55, console-logs/runs52.sh), reference view / heaviest view:

      | run | clocks CPU / GPU / RAM | fps (ref) | fps (heavy) | sweep with the old NRO (ref / heavy) | GPU load |
      |---|---|---|---|---|---|
      | 52 | owner's (1020 / 614 / 1600) | 19.1-19.3 | 23.2 | 16.7 / 15.3 (decoder on core 2) | 99 % |
      | 53 | 1428 / 768 / 2333 (CPU 765 mV, GPU 610 mV, SoC 737 mV) | 26.0 | 26.1 | - | 99 % |
      | 54 | 1785 / 844 / 2333 (CPU 935 mV, GPU 620 mV) | 27.8 | 27.6 | 27.4 / 26.4 | 99 % |
      | 55 | 1963 / 921 / 2333 (CPU 1035 mV, GPU 640 mV) | 29.0 | 28.0 | 28.8 / 28.0 | 99 % |

      At the owner's clocks the GPU is now the limit (it was the CPU: 80 % GPU load in sweep 1). From RAM 2333 up
      every point is GPU-bound and the CPU work does not show: 1428 / 768 / 2333 gives 90 % of the top point's
      frame rate for much less power (CPU 765 mV instead of 1035, GPU 610 instead of 640).
    - Run 57 (guard2.nro, block_guard.txt, owner's clocks, menu then the first level for 250 s): 522 of the 554
      machine copies reached, 150551 calls compared with the original, 78197 not comparable (they reach a call
      outside the copy; all 78197 had the same stores as the original before that point), 32 differed once and not
      when repeated (another thread changed their inputs), 152 registers that differed only in a NaN's sign:
      0 differences, no DIFFERENCE line. The 32 copies never reached are not checked.
    - msaa_level does nothing with the native renderer: only banjo_renut_tuning.cpp (the old renderer) reads it,
      and the native renderer already draws the game's MSAA targets single-sampled ("[msaa] surface ... made 1x",
      "Y still collapsed, not native MSAA"). Run 59 (msaa_level = 2, 1963 / 921 / 2333): 29.1 fps at the reference
      view, run 55 (4) 28.9; scene 17.2 vs 17.4 ms, copies 6.1 both. The toml's comment on it describes the old
      renderer.
    - Where 40 fps stands (2026-11-29): at 1963 / 921 / 2333 the reference view needs 34.4 ms of GPU a frame and
      the heaviest view about 36 ms; 40 fps is 25 ms, so the GPU work has to drop by about 30 % at 720p. Run 41's
      engine detail cuts (Coalesced.ini, a visual change) took about 11 %. The candidates left in the renderer: the
      resolve-bias copies (6.1 ms a frame at that point: a 32-bit host format for the 7e3 scene instead of
      RGBA16F would halve their bytes) and the 320 pass's PS n13000 (about 1.8 ms there, five times its bytes).
    - Why the dead-copy skip never skipped (runs 61-63): AbsorbResolvedInside (masseffect_native_targets.cpp), which
      runs on every resolve, began with BiasKeepAll(), so every new resolved texture submitted every pending bias
      copy (about 6 a frame, all of them; run 49's "other image / part of it" counts were these). It now drops from
      the pending list only the copies whose address it absorbs (they are read there). Run 63 (nvk63.nro, skip on,
      owner's clocks, ring decoder off): of about 12 bias copies a frame 5.2 are skipped and 7 read by a draw; no
      copy kept for any other reason.
    - Run 63 vs run 64 (the same nvk63.nro, skip on / off, owner's clocks), reference view steady windows:

      | run | skip | fps | edram_alias ms | GPU gap ms | scene ms | ring thread CPU |
      |---|---|---|---|---|---|---|
      | 64 | off | 18.9 | 10.0 | 2.3 | 25.6 | 94.5 % |
      | 63 | on | 19.0 | 3.9 | 8.4 | 25.5 | 95.0 % |

      6.1 ms of GPU work a frame less (GPU busy about 50 -> 44 ms), but the frame rate does not move: in the build
      without PGO the ring thread (95 %) is the limit at these clocks, and the GPU now waits for it (gap 8.4 ms).
      Light views 23.9 -> 26.8 fps. The hold and move screenshots of runs 61, 63 and 64 show the same picture
      (differences only at edges, from the camera's position).
    - The skip in the PGO + LTO build (pgo_use3.nro: run 50's profile, rebuilt with the absorb fix; ring decoder
      off, skip on), reference view:

      | run | clocks CPU / GPU / RAM | fps | without the skip (pgo_use2.nro) | GPU gap ms |
      |---|---|---|---|---|
      | 66 | owner's (1020 / 614 / 1600) | 21.1-21.7 | 19.4 (run 65) | 1.8 |
      | 68 | 1428 / 768 / 2333 | 27.9-29.0 | 25.6-26.0 (run 53) | 1.3 |

      Light views 24.1 -> 27.3 (owner's clocks) and 32.3 -> 35.5. Both points are GPU-bound again (ring thread
      84 % and 76 %, render thread 79 % and 81 %). At 1428 / 768 / 2333 the frame is scene 20.3 ms, full-screen
      passes 4.5, bias copies 2.5, 320 pass 2.1, resolves 1.4, depth imports 1.8.
    - Run 67 (pgo_use3.nro, skip off, 1428 / 768 / 2333) crashed 17 s after thread XT@8281AB58 started (the
      menu loading): "Unhandled guest access violation: read of guest 0x7022282D" in sub_82813450, called from the
      machine copy n_8281A2E8 at 8281A454 with r3 = r26 = 0x7021FD70. sub_8281A2E8 walks a command list and passes
      r26 = *(VdGlobalDevice or VdGlobalXamDevice, by KeGetCurrentProcessType) as the device; 0x7021FD70 is a stack
      address, the r27 slot of the save area __savegprlr_23 fills in sub_82813450's frame (r1 0x7021FD00). So r26
      held a stack value at the call: a register restored from the wrong slot on some path, or the device global
      overwritten. The machine copies and that code are the same in pgo_use2.nro; the first such crash in about 25
      runs of the night. Not reproduced. Runs 73-78 started pgo_use3.nro with console-logs/block_final_skip.txt
      (the play settings plus the skip, owner's clocks, no profiler) six times as a crash soak: no crash, reference
      view 46.4-46.7 ms a frame (19.4 fps before the skip), light views 27.1-27.4 fps (24.1), the same pictures as
      run 72 (pgo_use2.nro) at 150 s and 210 s. Run 79 left pgo_use3.nro and block_final_skip.txt on the SD.
    - ZCULL in the GREATER direction (runs 70-71): the linked NVK (dl/nfscarbon/out/mesa-sdk) always sets
      ZDIR_LESS, and banjo_gpu_zcull_greater's NVK_ZCULL is read by no code in it. With nvk_cmd_draw.c patched to
      read NVK_ZCULL (console-logs/nvk_zcull_greater.patch, built into nvk70.nro and pgo_use4.nro) and the key on,
      the scene took 25.4 ms a frame as without it (owner's clocks, skip on in both), same fps and picture. Either
      the scene does not test GREATER or the plane never holds valid data (depth imports each frame). NVK's library
      and source are back as they were.
    - What the reference view's GPU time is (owner's clocks, skip on, ms a frame): scene 25.5, full-screen passes
      without depth 6.3, bias copies 3.9, 320 pass 2.7, resolves 2.1, depth imports 2.2, 640 pass 1.0. Which clock
      each part follows (the sweep's per-Swap categories, ms a frame): the scene 32.7 / 25.7 / 21.6 at GPU 461 / 614
      / 768 (RAM 1600) and 18.7 / 17.7 / 16.0 at 845 / 922 / 998 (RAM 2333), so it follows the GPU clock (about
      0.65 of each clock step), as does the 320 pass (3.4 -> 1.7); only the bias copies follow RAM (9.2 at 1600,
      6.1 at 2333). Point 7's 1 % over point 6 is the ring and CPU showing (2.3 ms of gap a frame), not memory. An
      earlier version of this note called the scene memory-bound; it is not. Shader work and the copies' bytes
      both count: the host format of the 7e3 scene (RGBA16F, 8 bytes a pixel, where the console has 4) halves the
      copies, a visual change (B10G11R11F has 6 / 6 / 5 mantissa bits instead of 7, and no alpha).
    - Run 80 (console-logs/block_diag80.txt: vulkan_pipeline_executable_info, banjo_diag_shader_stats and
      banjo_diag_shader_asm; owner's clocks; NAK assembly in console-logs/run80/shader_asm/), fragment stages:

      | PS | what | instructions | static cycles | GPRs | warps/SM | spills |
      |---|---|---|---|---|---|---|
      | n13000 | DOF 4x4 downsample (320 pass) | 623 | 1947 | 64 | 32 | 0 |
      | n6935 | scene material | 703 | 3794 | 40 | 48 | 0 |
      | n9741 | scene material | 733 | 3830 | 40 | 48 | 0 |
      | n9965 | scene material | 694 | 3822 | 32 | 64 | 0 |
      | n11719 | scene material | 604 | 3734 | 40 | 48 | 0 |
      | n2070 | scene material | 513 | 2839 | 40 | 48 | 0 |
      | n22800 | scene | 196 | 1362 | 24 | 64 | 0 |
      | n14487 / n8680 / n21947 / n613 | full-screen passes | 84-150 | 1136-1504 | 24 | 64 | 0 |

      No spills anywhere. n13000 issues its 32 fetches (16 RGBA16F rgb, 16 depth r) up front, so their results
      hold 64 registers; its 623 instructions are 128 fmnmx (the Xenos RCP / LOG clamps and max4), 116 mov
      (vector operands of tex), 16 log2 + 16 exp2 + 17 rcp: about 0.25 ms of issue for 57600 pixels, a tenth of
      its 2.4 ms. The rest is the texture path (32 warps of 32 pixels each reading 4x4 RGBA16F blocks is more
      than the SM's texture cache holds; untested). The material shaders' sel / isetp.eq.i32 blocks are the
      texture sign and gamma decode of slots that can have signs (a uniform branch skips a slot whose signs are
      0). Nothing here is removable without changing results; no change made.
    - What the scene's GPU time is made of (owner's clocks, reference view, steady windows; two diagnostics keys,
      both off by default and both breaking the picture: banjo_diag_scene_scissor_1px gives every draw into the
      1280 scene target a 1x1 scissor, banjo_diag_scene_one_triangle draws at most one triangle of each):

      | run | NRO / keys | scene ms | fps | gap ms | ring thread |
      |---|---|---|---|---|---|
      | 79 | pgo_use3.nro | 25.5-26.0 | 21.5-21.8 | - | 83 % |
      | 82 | diag82.nro, scissor 1x1 | 15.5-15.7 | 20.4-22.0 | 11.5-18.2 | 89-95 % |
      | 83 | diag83.nro, scissor 1x1 + one triangle | 2.6 | 21.2-22.0 | 24.8-26.0 | 95 % |

      So of the scene's 25.6 ms about 10 ms is pixels, about 13 ms is vertices and their triangles (fetch, VS,
      clipping, setup), about 2.6 ms is per-draw work (about 1.3 us a draw). Run 46's per-draw table (a
      different view, the top 24 pixel shaders only) gives about 200 K vertices in 214 scene draws, so a vertex
      costs about 13 ns, some 8 GPU clocks at 614 MHz, far above what its VS instructions need (the main VS,
      n5514, is 587 static instructions, most of them g_InputRemap select chains that a uniform branch skips
      when a location's remap is the identity). Not resolved yet. Also: with the scene's pixels gone the frame
      rate did not move (22 fps), the ring thread is then 95 % busy: at the owner's clocks the CPU side caps the
      reference view at about 22 fps by itself.
    - The start-up crash (runs 67 and 84, the same addresses both times): sub_82813450's first device read,
      `lbz r11,10941(r31)`, with r31 = r3 = 0x7021FD70; sub_8281A2E8 (machine copy) passed it from r26, which it
      loads from *VdGlobalDevice. 0x7021FD70 is sub_8281A2E8's r1 - 0x30, the r27 slot of a callee's
      __savegprlr from that r1. The chain is sub_82A09BE0 -> sub_8281AB58 (machine copy, the thread XT@8281AB58,
      which starts twice at once: threads F800003C and F8000040) -> sub_8281A840 (original) -> sub_8281A2E8
      (machine copy) -> sub_82813450; the crash is on F800003C about 18 s after the thread starts. In 42 starts
      with the machine copies (runs 43-84) it crashed twice, in about 60 without them never. The copies'
      calls were checked by script (registers stored before each real call against those loaded after): the
      only load without a store is at KeGetCurrentProcessType, before r26 is loaded, and harmless. The two
      copies on that chain are now off in app/src/cpu/hot/localized_bulk.txt ("8281A2E8 off", "8281AB58 off";
      app/generated/hot/banjo_hot_bulk_0.inc and _7.inc changed to match until the next codegen): off85.nro.
      Soak 85 (console-logs/soak.sh: 30 starts of 45 s with off85.nro, one without a log): 0 crashes in 29;
      runs 86-89 with it did not crash either. At a 5 % rate 29 clean starts happen by luck about 23 % of the
      time, so this is a likely fix, not a proven one; the cause inside the copies is still unknown.
    - Run 88 (vert88.nro: off85 plus the vertex counts in the "GPU per Swap" line, `N kvert, M kprim` per
      category when masseffect_native_stats_pipeline is on; console-logs/block_pstats84.txt): the reference
      view's scene runs about 565 K vertex shader invocations and 260 K clipped primitives a frame (the 640 pass
      36 K / 37 K), so its 13 ms of vertex work is about 23 ns a vertex, some 14 GPU clocks at 614 MHz.
    - Run 89 (off85.nro + block_final_skip.txt, owner's clocks): 21.1 fps steady (one window at 14.6 is the
      load), 21.8 moving, no crash. This is what the SD holds (console-logs/final_nro.txt / final_block.txt;
      revert: pgo_use3.nro, the same build with the two copies on).
    - Unread vertex outputs: the material shaders' VS (n5514 with PS n6935, run 80's NAK dump) stores position
      and 22 generic vec4 attributes a vertex; the PS reads parts of 4. banjo_gpu_vs_outputs_unwritten leaves
      the unread ones unwritten in the SPIR-V, but NVK compiles each stage alone (no varying link) and NAK's
      nir_lower_undef_to_zero turns them into stores of 0, so all 22 stay in the attribute map. Patched NVK
      (tools/nvk/nvk_link_varyings.patch, nvk_shader.c: nvk_link_varyings_me links the last pre-raster stage
      to the FS of the same pipeline with nir_remove_unused_varyings; without an FS but with fragment state,
      no generic output is kept; the NAK revision in the cache UUID goes 1 -> 2 so no old shader is reused).
      Built by compiling that one object with builddir-switch's compile_commands.json and replacing it in
      dl/nfscarbon/out/mesa-sdk/lib/libvulkan.a (the old archive: libvulkan.a.orig_varyings), then relinking
      app/out/switch-pgo-use: lnk90.nro (off85's tree plus the vertex counts; the diagnostics keys stay off).
    - Run 90 (lnk90.nro, block_pstats84.txt, owner's clocks) against run 88 (vert88.nro, the same toml), the
      reference view's steady windows, ms of GPU a frame:

      | run | NVK | scene | 640 pass | GPU gap | fps | overlay GPU / CPU core |
      |---|---|---|---|---|---|---|
      | 88 | as shipped | 25.6 (563 kvert) | 1.1 | 12.7 | 20.3-21.7 (overlay 22.0) | 99 % / 98 % |
      | 90 | varying link | 17.4 (580 kvert) | 0.4 | 17.2 | 20.4-21.7 (overlay 22.1) | 80 % / 100 % |

      The same picture (hold.jpg of both runs). 8 ms of GPU work a frame less, a third of the scene, and no fps
      at the owner's clocks: the CPU side (the ring thread) caps that point at about 22 fps.
    - Run 91 (lnk90.nro, block_final_skip.txt, 1963 / 998 / 2333, CPU 1035 mV, GPU 675 mV): the reference view
      holds 38.3-39.2 fps (run 55, the same clocks before the skip and the link: 29.0), moving 33.2-48.2. GPU
      87 %, the ring thread 96.8 % busy: 1960 draws a frame at 13.0 us each (Draw/Copy 9.9, the rest 3.2), 25.5 ms,
      which is the 39 fps cap. 40 fps at that point needs the ring's per-draw work about 10 % lower.
    - Run 92 (owner's clocks back, the play toml): the toml and config_orig.ini went up over FTP (verified), then
      the console stopped answering on the network and over MTP before the launch (07:53). The SD should hold
      lnk90.nro + block_final_skip.txt + config_orig.ini; not read back.
    - The console came back at 10:17 (rebooted; the HOME menu showed run 84's 05:57 crash dialog, which blocked
      sphaira's launch until dismissed). SD read back: config_orig.ini and the play toml's keys, as intended.
    - Run 93 (lnk90.nro, block_prof93.txt, Nintendo's speeds at the owner's request: clocks/config_stock.ini,
      [05076EDE2BCC9000] 1020/460/1600 handheld, 1020/768/1600 docked; handheld here): 21.3 fps steady, 21.0
      moving. Both sides cap at about 22 fps on their own: the GPU is busy about 43 of 45 ms a frame (scene 22.2,
      full-screen passes 7.3, EDRAM alias 3.9, 320 pass 3.5, copies 2.4, imports 2.8) and the ring thread is 96 %
      busy (22.8 us a draw x about 1960 draws). 40 fps there needs both cut by about 45 %. Ring profile (one in-level
      30 s report): Draw 21 %, Type3 13 %, memcpy 8 %, CrcFingerprint 4 %, InvalidateTexturesAt 3 %, EDRAM sync 3 %,
      the extent estimator 3 %, memcmp 2 %. The CPU profiler's log on the SD had reached 154 MB (appended every
      run; too big for nxdbg get): me_test.sh now empties it over FTP before each launch.
      At stock the "edram_alias" 3.9 ms is mostly the resolve-bias copies (EnsureCapacityConversionEDRAM4 files
      "resolve bias" under alias): 4 read copies a frame of the RGBA16F 1280x720 scene, about 15 MB each, which is
      what 1600 MHz RAM moves in that time. Run 41's engine detail cuts removed only 3 % of the draws (1959 -> 1899),
      so they do not lift the ring's cap either: at Nintendo speeds no lever found (renderer work, detail cuts)
      reaches 40 fps; the overclocked point (run 91, 38-39 fps) is the only one near it.
    - Runs 94-95 (Nintendo speeds, inc94/inc95 builds, reverted): banjo_gpu_bias_incremental copied only the EDRAM
      tiles written since the previous bias copy (owner versions plus the published areas, a watch on clears and
      copies into either image). Of about 250 copies per 10 s, 0 went out in part: about 1 a frame failed the
      checks at the frame start (a new scene target Image, a pass clear), and every other one found the whole
      rectangle dirty. Each interval between two copies holds at least one 3D draw without a proven rectangle,
      published with the whole-window scissor (PrepareDrawEDRAM4: only CPU-executed VS draws get edram_bounds_rect),
      as the item above already predicted. CPU-side tracking cannot shrink these copies; what is left is GPU-side
      dirty tiles, fewer bytes a pixel (a 32-bit copy), or one copy a frame shared by the readers (a visual change).
      21.9 / 21.0 fps, the same as run 93.
    - Textures (run 93's upload report, in the level): BC1 187 MB, RGBA8 11 MB, BC3 5 MB; no CTX1 or DXN. The R8
      748 MB are the videos' planes. Everything the level samples is already block-compressed on the GPU.
    - Run 96 (lnk90, Nintendo speeds, banjo_diag_no_mips = true: every sampler on its base level): scene pass 23.6
      -> 25.3 ms moving, 13.4 -> 14.6 ms holding, fps 21.1 -> 20.5 moving. Texture reads are a small share of the
      scene pass: a mip bias the other way (blurrier) would save about 1 ms. Mesh LODs cut triangles, not draws,
      and the cap at the overclock is the ring's per-draw CPU time.
    - Run 97 (rr97.nro, Nintendo speeds, play toml): banjo_ring_range_resume. The ~360 range invalidations a
      second each walked the whole list of filled sampler-cache slots (it is not cut while the cache lives across
      frames: thousands of entries, about 80 us a call). Each range now resumes where its last scan of the list
      ended; a slot filled after any range scan is listed again (and gets its generation before a rebuild, which
      could leave it off the list before). 117K slots checked per 10 s instead of about 14M, the same entries
      cleared per resolve (3.15 vs 3.28). Ring 22.8 -> 22.55 us a draw at the reference view, 3-5 % in the
      heavier city views.
    - Run 98 (rr97.nro, block_ringalone98.txt, now the play toml): switch_thread_cores with every 0x3 thread on
      0x1 (core 0), so the ring (banjo_ring_core = 1) has core 1 alone. Ring 22.55 -> 20.77 us a draw, 44.6 ->
      40.8 ms of work a Swap; the other threads' CPU and the render thread unchanged (core 0 about 85 % busy).
      21.1 fps moving, as before: at Nintendo speeds the GPU (99 % in the overlay) is now the only cap. Against
      run 93 the ring is 9 % faster a draw; at run 91's overclock (13.0 us a draw, 25.5 ms, 39 fps cap) that
      would be about 11.8 us, 23 ms, a 43 fps ring cap, with run 91's GPU (87 % busy at 39 fps) at about 45.
    - Slight overclocks (the owner's request; console-logs/slight_ladder.sh, stopped after run 99 when the owner
      started playing; run 100 had already put clocks/config_1224_768_1600.ini on the SD). Run 99 (1020 / 768 /
      1600, rr97.nro, block_ringalone98.txt), moving: 21.8 fps; GPU about 31.6 ms busy a frame (scene 15.1,
      full-screen 5.8, bias copies 3.9, 320 pass 2.2, copies 2.0, imports 1.9) with 15 ms idle; the ring 41.4 ms
      (20.9 us x 2005 draws): CPU-bound. The owner reports about 27 fps, unsteady, at CPU 1590 / GPU 768: the ring
      would be about 27 ms there and the GPU about 32, two caps close together (heavier views push the ring past
      30 ms). With RAM 2333 (CPU 1590 / GPU 768) the owner reports 35 fps: the memory-bound GPU parts (bias
      copies, imports, copies) shrink, GPU about 28 ms. 40 needs about 25 ms on both sides: GPU about 921 MHz,
      CPU about 1785 (estimates from runs 98-99).
    - The owner: inside buildings pitch black, human models buggy (their session renut_141, the tutorial). Every
      run had been dropping about 90 draws a frame with cause 25 ("vertex stream without stride": a vfetch with
      stride 0, every vertex reading the same element) and drawing nothing for one VS (1AC674EEA9776D2E, no PS;
      seven shader objects "not in the library", likely the 42 VS the harvest's translator could not take).
      banjo_native_stride_zero (sz107.nro, run 106) binds such a stream with a Vulkan stride of 0 and copies one
      element (the furthest attribute + 16 bytes); the stride-aligned reserve is skipped for it, the 10-11-11 repack
      converts the one element, the rectangle expansion still rejects it. Run 106: 0 rejected draws (was 25 x
      ~68K a run), 1300-2500 stride-0 streams per 10 s, the rooftop picture unchanged. sz107 also carries
      banjo_ring_state_run (type-0 render-state runs without special registers stored in one pass). The owner
      added a HOME-menu forwarder after sphaira: the game then runs as 05B78DA816F1F000 (their profile: RAM 2333).
    - Run 108 (sz107, `banjo_shader_misses`, `../console-logs/run108/shader_misses`): VS 1AC674EEA9776D2E is the
      library's vs_c805efaa36153658 (33 words, one POSITION fetch, position plus one interpolator export). Besides
      the fetch words, D3D had rewritten instruction 9, the export to interpolator 0, as one that writes nothing
      (C80F8000 00D0D000 E2000000 -> C8000000 00000000 02000000): it strips the VS exports the bound PS does not
      read, here all of them (no PS). The identity predicate (me_shader_identity.h, used at load and at draw) now
      takes such an instruction as the same program (StrippedInterpolatorExport: loaded writes nothing, RETAIN_PREV,
      vector op without side effect; library exports to an interpolator 0-15 only); check:
      tools/check_stripped_export.cpp. NRO se109. Test runs launched from sphaira (05076ede...) run at stock clocks:
      the owner's config only has the forwarder's section.
    - The owner's album shot (12:57, main menu, Faith on a roof; read by name: the album file name is the title ID
      under AES-128-ECB, console-logs/user_session2/album) shows her self-shadows as big square blocks. The
      shadow map is the 864x864 k_24_8 resolve at 1237F000: about 150 copies per 10 s, "0 with draws" in every
      report of runs 106-108 and the owner's session. WRONG reading: the depth-resolve path calls NoteCopy with 0
      draws always (masseffect_native_targets.cpp, depth resolve), so the counter says nothing about depth.
      se109 on the console (13:05, renut_145): no unresolved shader pairs left (VS 1AC674EE identified); shadows
      not yet checked at the scene. Open lead: "depth-resolve/color->depth" about 630 transfers (2500 tiles) a
      second right before the shadow-map resolves (D5A0 depth over the C400 7e3 scene color, depth clears
      redirected into the color owner): tile-sized (80x16) wrong depth in the shadow map would give exactly the
      rectangles on Faith. A/B: masseffect_native_edram4_clear_consumer = false at the intro scene.
      The forwarder's section sets only handheld_mem=2333 (CPU/GPU from the defaults): tutorial start 23.5 fps,
      GPU 42 ms a Swap (scene 21.7, scene_no_z 6.4, edram_alias 2.6).
    - The Faith scene (renut_144 from 12:57:56, 14 fps): edram_alias 2.7 -> 27-29 ms. New in that scene: "color
      alias" ~290 a 10 s (the tutorial has none), C2D0 f2 (UNORM10) <-> f3 (7e3) whole 1280x720 (720 tiles) both
      ways, ~2 a frame; "GPU time by pass" [cat 12 VS3 PS720] 2.2-2.3 s per 10 s = the compute 16f->16f
      conversion (pipeline 2), ~7.6 ms each. masseffect_native_conversion_frag (default false, never tried here)
      does the same word math as a fragment pass (me_edram_color_to_color.frag): block_frag110.txt.
    - Run 110 (se109 + block_frag110, forwarder, new story game unskipped, ../console-logs/run110): title 43 fps,
      menu/video 30, tutorial start 23.5 (GPU 42 ms). The intro (video, then a short in-engine flyover with Faith
      far away) has no color alias at all: 0 fragment conversions, so frag110 is not measured yet. The owner's
      Faith close-up came 40 s into their tutorial save (CharTextures.tfc streamed then); trigger unknown.
      block_frag110 left as the play toml.
    - Runs 111-113 (2026-11-29 13:2x-13:58, se109 + block_frag110 / block_trace112, ../console-logs/run111..113):
      the Faith close-up was not reached: unskipped intro (scene_01.bik, 76 s, all cel-shaded), movie skipped,
      tutorial prompts (L jump, ZL crouch, MINUS objectives, hint), pause -> skip training (prologue with credits),
      walking forward (falls at the first gap). 0 color alias in all of them. Attract_Movie.bik has a dark-haired
      Faith in black, so the owner's shot (blonde, red top, in-engine) is neither video. The tile trace
      (masseffect_diag_trace_tile = 800) logs every draw request and the log keeps only the last seconds: useless.
    - masseffect_native_pcf_cheap does nothing in this game: no shader in the library reads spec bit 15
      (shaders/XenosRecomp/shader_common.h has no PCF define). The projection shader (e.g. ps_0678a3308a1bfb5c) is
      UE3's 4-sample manual PCF (SampleOffsets, compare, dot 0.25); no getWeights2D anywhere. The 864 shadow map
      gets the game's own bias (offset 6e-05 -> 1006 units) and not ours (target_shadows needs pitch >= 1600).
    - The Faith-scene alias, read from renut_144: each frame the game resolves the 1280x720 scene at 2D0 to
      129F0000 as k_2_10_10_10 (format 7) as well as k_16_16_16_16_FLOAT (32). The format-7 resolve syncs an f2
      view from the f3 owner (whole 720 tiles, compute, ~7.6 ms), then the next f3 draw (VS10796/PS11662) converts
      them back (~7.6 ms) although nothing wrote them: 'sync cache: 17 tiles skipped'. The version cache should
      skip that (Publish keep_version notes the old owner); why it does not is open (RestoreContent forgets the
      notes when invalid_content is set, line ~9748, a candidate).
    - Runs 114-119 (2026-11-29 14:0x-15:37, tutorial, forwarder clocks 1020/460/2333, ../console-logs/run114..119):
      gameplay is GPU-bound at 42-49 ms a Swap (scene 21.7, scene_no_z 7.1, 320 3.4, gap 3.6, edram_alias 2.6,
      copies 2.1, edram_import 2.1): 22-23.5 fps standing, 19-21 in the ~40 s stretch of the walk where the scene
      color round trips (alias 5.6-8.8 ms). Per-draw table (run 114, serialized frame 34 ms, 1315 draws): PS n13000
      (UE3 DOF downsample, 16 color + 16 depth fetches a pixel, 320x180) 3.2 ms = 55 ns/frag, the costliest draw;
      then n6935/n2070/n11719 ~1.8-1.9 ms each. 40 fps needs 25 ms: not reachable at GPU 460 MHz by renderer cuts.
      The round trip is not a cache bug (trace runs 115-116, masseffect DiagRoundTripEDRAM4 lines): UE3 resolves
      2D0 raw (guest 10 -> k_2_10_10_10 at 129F0000, f3 -> f2 sync), uses 2D0 as 8888, then copies 129F0000
      (fetch format 54, point) back into 2D0 as f2 and draws 7e3 on it, which converted the 720 tiles f2 -> f3.
      banjo_gpu_edram4_restore_copy (default on, rs117/rs118): when that copy back is the point-sampled passthrough
      (VS vs_86444c359aec9cbe = n12138, PS ps_917dcd97b06e32a1 = n13149, replace blend, mask F, full proven
      overwrite of exactly the resolved rectangle, texture revision unchanged), views that still hold the tiles'
      resolve-time versions and were not written since (ImageNative::edram4_write_seq) are noted at the copy's new
      versions. ShaderEntry::discards cannot gate it (every translated PS has the alpha-test and blend-skip kills).
      Run 118: 15-34 restores a 10 s, alias in the stretch 5.6-7.1 ms (run 115: 6.0-8.8). The rest of those frames
      (run 119 trace) copy back with VS n12302 / PS n12959, which also samples the f0 pass (12658000): new
      content, the conversion is real. Pictures unchanged.
      Run 120 (rs118, block_frag110 + masseffect_gpu_marks_categories = false, same route): standing 22.6-23.1
      fps against 22.3-23.0 with the ~60 per-category timestamps a frame: their cost is in the noise; left on.
      The title screen runs 43 fps at GPU 23 ms. Play setup after these runs: rs118.nro + block_frag110.
      The frame is bound on both sides at 1020/460: the ring thread (core 1) does 38-43 ms of work per Swap
      (standing: ~1950 draws at 20 us, Draw/Copy 15 us of it; walk stretch: ~1000-1270 draws at 30-37 us), one
      submission per frame, slot fence waits ~0.1 ms a frame, and the GPU idles 2-4 ms a frame ("gap") waiting
      for it. 40 fps (25 ms) needs both the ring thread and the GPU cut by ~40 %, or higher CPU and GPU clocks
      (estimate: CPU ~1785, GPU ~770-800 MHz). The shadow-map strip clears (D5A0 over the C400 scene color) give
      ~62 single-tile color->depth imports a frame, already mostly batched (11450 of 14164 passes saved a 10 s).
      Correction: in the walk stretch of run 118 the ring thread was only ~68 % busy (thread CPU line); its
      "work per Swap" includes slot fence waits, so that stretch was GPU-bound.
      Run 121 (owner-approved clock step, forwarder section handheld_cpu=1224 handheld_gpu=614, RAM 2333;
      clocks/config_me_1224_614_2333.ini; rs118 + block_rs118, same route): title 53 fps (was 43), standing
      25.9-26.4 fps (was 22.6-23.7), walk stretch 25.3-27.2 (was 21.2-23.2). Standing is ring-bound now: ring
      thread 88 % busy, 34 ms CPU a Swap (~1950 draws at 17.5 us, Draw/Copy 13.1 us), GPU busy ~32 of 38 ms.
      Walk is GPU-bound: GPU busy ~36 of 37.4 ms (scene 13.9, scene_no_z 5.5, alias 9.1 of which the
      720-tile frag conversion pass VS19/PS720 4.0, 320 2.6, copies 1.9, import 1.8+0.6), ring 67 % busy.
      The category marks are TOP_OF_PIPE: a conversion's barrier wait for the scene pass before it lands in
      "edram_alias", so per-category times smear across passes; the totals and gap are sound.
      Run 122 (st121.nro = rs118 + banjo_diag_ring_stages, same clocks and route): ring per guest draw standing
      17.9 us = Draw() 13.1 (1.45 outside the targets + 11.7 targets) + 4.4 PM4/registers; of the ~76 % of draws
      that take the whole targets path: EDRAM preparation 2.0, Vulkan draw (draws module) 11.7, publish 0.56;
      Copy() 0.32 per guest draw. The draws module's own stages (1 in 64 timed): uploads 4.7 (constants and
      vertex/index persistence), pipeline 2.9, textures 2.6, indices 2.4, recording 1.5, pass 0.7, state 0.5.
      No single hotspot. CPU budget standing at 1224 MHz, 26 fps: ring 88 % of core 1, the game's render thread
      (XT@82385C28) 72 % of core 2, core 0 ~70 %: at 40 fps every core would need ~110 %, so 40 fps at this CPU
      clock needs ~35 % cuts on all three threads, not only the ring.
      banjo_gpu_edram4_direct_resolve (default on, dr123/dr124; A/B target 58): UE3's raw k_2_10_10_10 resolve
      of 2D0 (f2 view, tiles owned in place by the f3 7e3 view) is one fragment pass from f3 into the texture
      (me_edram_color_to_color.frag with classes 3 -> 2, A2B10G10R10 attachment) instead of the 720-tile
      f3 -> f2 conversion plus the format blit; f2 stays unsynchronized (lazy). The skipped sync used to note f3
      at the resolved versions (keep_version publish of f2): the direct path notes f3 itself and sets it
      exported, or the restore copy finds no candidate (run 123: reason 12 every frame, restores 0). Run 124
      (A/B every 20 s, same route): 24-62 direct resolves a 10 s in the walk, restore copies working again
      (30-50 a 10 s), pictures unchanged; walk 26.1-26.6 fps and GPU 37.6-38.4 ms a Swap in both halves, so
      no measurable gain (the conversions come in only about half the frames there). Kept in the tree; the
      play setup stays rs118 + block_frag110. The routes of runs 123/124 ended at other spots than run 121
      (the stick walk diverges), so end-stretch fps across runs is not comparable (run 124 end: 33 fps).
      Four cores: the owner's forwarder already has an NPDM override granting CPU 0-3
      (sdmc:/atmosphere/contents/05B78DA816F1F000/exefs/main.npdm, name banjo-nx, its own program id): the
      process runs with cores 0xF, system core 3 (logged now at the decoder's start: "ring split: process
      cores ..."). banjo_ring_decoder_core takes 3 now (range -1..3; RexSwitchPinCurrentThreadToCore moves a
      thread to the system core). Run 125 (fc125.nro, block_rs118 with banjo_ring_decoder = true and
      banjo_ring_decoder_core = 3, same route): standing 26.9-27.4 fps (run 121: 26.0-26.4), the executor 25 ms
      of work a Swap (12.8 us a draw) and 79 % of core 1, the decoder 43 % of core 3 (of its 33 ms a Swap, 15 wait
      for the executor's answers), the render thread 78 % of core 2, GPU busy ~32 of 36.8 ms. No new stalls (the
      large slot fence waits and >100 ms frames as many as or fewer than run 121). Play setup since 17:06:
      fc125.nro + block_play126.txt (block_frag110 + decoder on core 3 + banjo_gpu_edram4_direct_resolve =
      false). Now three limits of 29-32 ms a frame (executor, render thread, GPU) and the frame at 36.8: they do
      not overlap fully.
    - Runs 127-128 (2026-11-29, 1224/614/2333, same route). 409 of the decoder's 434 waits a Swap in run 125
      were EVENT_WRITE_ZPD (occlusion queries; copies 23), each until the executor had drained everything before
      it. banjo_ring_zpd_queued (default on, A/B target 59) makes the query a queue item (kSplitZpd) the
      executor runs in stream order. Run 127 (zq127.nro, A/B every 20 s): calls a Swap 25-90 in the on halves
      (400-830 off), but the decoder still waits 12.8 ms a Swap (now at the copies) and fps is the same in both
      halves (walk 27.5 / 26.9, end 33.1 / 33.1). Kept on. In the tutorial the executor waits on the GPU for
      under 1 ms per 10 s (slot fence waits 8 ms per 10 s) while the GPU idles 4.5-5 ms a frame between
      submissions (one work submission a Swap; "gap"): so the GPU is not the limit there, the CPU chain is
      (render thread 80 % of core 2, executor 77 % of core 1, decoder 43 %, each idle 7-10 ms a frame waiting
      on the others). The ring's WAIT_REG_MEM on 1FC9B000 (ref 4, the flip) is ~0.1 ms a frame in the
      tutorial; it grows to ~3.5 ms only at 33 fps. Run 128 (mirrorsedge_present_interval = 0, flip at once):
      tutorial 27.3-27.8 fps vs 26.7-27.6 at 1: no effect, the play setup keeps 1.
    - Run 129 (zq127.nro, CPU profiler, same route; tutorial block 7): the render thread XT@82385C28 spends 18 %
      of its samples (~6.6 ms a frame) in Swap's throttle and ~30 ms a frame in game code (top sub_8278B508 9 %,
      a 2000-instruction render function; the hooks sub_82805728 2.8 %, sub_82817158 1.5 %). The throttle: Swap
      saves the write pointer at device+14940; the next Swap (sub_828130F0, the new segment, or Swap's own end)
      waits in sub_82813C40 (polling sub_827FF5D0) until the read pointer (*device+10896) has passed it, i.e. one
      frame between the render thread and the ring executor, whose kSplitBatch item writes the read pointer.
      Executor: 21 % condvar idle, Draw 17 %, memcpy 7 %, CrcFingerprint 5 %, EDRAM4 sync/publish/prepare ~7 %.
    - Run 130 (zs130.nro, A/B every 20 s, target 60): mirrorsedge_swap_frames_ahead = 2 (Swap hook: the original
      gets the write pointer of the Swap before the last at device+14940, two frames between the render thread and
      the executor; default 1). Tutorial on halves 28.7 / 28.0 / 28.4 fps vs off 27.4 / 27.4 / 26.9 (+4 %);
      screenshots of the walk and the end unchanged. Costs about one frame of input latency, so it is left off in
      the play setup (owner's call). The stages stay at 28-32 ms each (render thread 80 % of core 2, executor 77 %,
      GPU ~32 busy + 3-4 gap): 40 fps needs ~25 % off each of the three at 1224/614.
    - Run 131 (zs130.nro, two frames ahead on, CPU profiler; two button presses lost to a network drop, the
      route stayed in the prompts): 28.2-28.5 fps. The render thread's Swap wait is gone, but it waits as long
      (13.7 %, ~4.8 ms a frame) in the same read-pointer poll from sub_827FE638 (Direct3D's resource lock: waits
      until the read pointer passes the resource's last use, called from game code sub_8278DAC8): the game's
      dynamic buffers keep it about a frame ahead of the executor either way. The decoder is now the busiest
      stage: 33.4 of 35.3 ms a Swap, 13.5 of them waiting at the ~26 copies (the only calls left).
      The owner set the clocks: stay at 1224/614. The owner then said to keep mirrorsedge_swap_frames_ahead = 2
      (play block block_play133.txt = block_play126 + that line).
    - Run 132 (cq132.nro, two frames ahead, A/B every 20 s, target 61): banjo_ring_copy_queued (default on) queues
      a copy (kSplitCopy, RegistersCopy by value; DeadUndecided and the Resolve marker's size on the decoder) when
      the tile passes take nothing from it (tiles pass 0, or pass 2 without skip); the rest stay calls. On halves:
      3-4 calls a Swap, decoder 25-26 ms a Swap (of it 7.2-7.6 waiting) vs 32 and 12-13 off; tutorial 30.2 / 30.2 /
      28.5 fps vs 28.8 / 28.9 / 26.0 / 29.2 off (about +5 %); copy/clear failures 0.94 % of copies (run 131: 0.92 %);
      screenshots of both halves alike. The remaining wait is the Swap call (the decoder waits until the executor
      has drained the frame).
    - Run 133 (ss133.nro, two frames ahead, copies queued, A/B target 62): banjo_ring_swap_queued (default on)
      does the Swap's bookkeeping on the decoder (swaps_, the tile-pass reset, trace, A/B switch) and queues the
      present (kSplitSwap: fetch constants 0-5 and the size; the executor bumps counter_ and presents without
      reading the gamma ramp; a Swap after a ramp change stays a call). Tutorial on 30.2 / 29.0 / 30.5 vs off
      29.7 / 29.8 / 27.0: within the noise. 2-3 calls a Swap stay in both halves and the decoder still waits
      5.5-7.8 ms: the copies inside tile pass 1 (banjo_gpu_tiles_once runs ClearTilesOnce on the executor and
      keeps its answer). Tiles once has drawn no scene once in any run (0 scenes drawn once in runs 11-28; since
      run 28's one-pass scene it never even reaches a second pass, so it never reports).
    - Run 134 (ss133.nro, block_play133 + banjo_gpu_tiles_once = false): 0 calls, decoder 13-19 ms a Swap with no
      waits; tutorial prompts 30.0-30.3 fps, GPU-bound (33.1-33.4 ms a Swap: scene 16.7, full-screen passes
      without depth 5.2, 320 pass 2.6, alias 2.6, imports 1.7, copies 1.7, idle 1.4-1.6). That run's end view
      ran 26.2-26.6 fps with "edram_alias" 8.3-9.0 ms: one 720-tile 16F -> 16F color alias (fragment pass, label
      VS19 PS720) of about 3.7 ms plus the bias copies in the same interval.
    - Run 135 (to135.nro, A/B target 63 = tiles once taken or not, every 20 s): prompts on 30.1 / 29.3 vs off
      29.9 / 29.8, end view on 28.7 / 29.9 / 29.9 vs off 27.1 / 29.8 / 30.0: the same. This end view held about 30
      fps with alias 3.5-4.4 ms, so run 134's dip was the camera position. Tiles once goes out of play:
      block_play135.txt (block_play133 + banjo_gpu_tiles_once = false) on to135.nro, installed 18:50.
      Where it stands at 1224/614: GPU 33 ms a frame in the tutorial (40 fps is 25 ms), and the game's render
      thread at 93-95 % of a core (run 131: 13.7 % of it yielding in the resource-lock wait, so about 27 ms of
      work). The CPU pipeline is no longer the limit; the renderer levers without a visual change are used up
      (bias copies, 320 pass, MSAA already 1x, textures BC1, shaders checked in run 80). Run 41's engine detail
      cuts were about 11 % of the GPU.
      The owner, asked which visual cuts to test, chose only "one glass copy a frame" (not the engine detail cuts).
    - Run 136 (bo136.nro, block_play135 + banjo_gpu_bias_once, A/B target 64): once a draw has read a bias copy,
      later identical copies of that frame into the texture are not made. Read copies 4 -> 2 a frame (the other
      ~2 differ in source or rectangle), dead ones 0. Prompts on 31.4 / 30.5 vs off 29.9 / 29.8, end view on
      27.6 / 27.8 vs off 26.6 / 26.7 / 26.8: about +3.7 %. But it is not only glass: the same spot 20 s apart
      (console-logs/run136/compare_bias_once.jpg; run 134's end shot agrees with the off half) loses the glow /
      haze over the buildings and the sky (top-left mean RGB 55/82/123 -> 34/68/122): the later copies feed the
      glow pass. Off in play (default false); play setup to135.nro + block_play135.txt reinstalled 19:07.
      Owner: "is the performance increase worth it? yes -> keep, no -> remove": not worth it (+1 fps for the
      game's signature glow), so banjo_gpu_bias_once was taken out of the tree again (only bo136.nro has it).
    - Run 137 (to135.nro, block_play135 with banjo_gpu_edram4_direct_resolve on, A/B target 58): the steady-state
      round trip (trace "EDRAM4 round trip", reason 2) is C2D0 f3 -> f2, 720 tiles, about every third frame
      (UE3's raw 2_10_10_10 resolve), one conversion per restore copy. On halves: 0 conversions, 95-124 direct
      resolves a 10 s instead. fps the same: prompts on 30.1 / 29.5 vs off 29.8 / 29.8, end view on 28.9 / 29.4
      vs off 26.5 / 29.8 / 30.2 (one full-screen pass replaces another of about the same cost). Stays off.
      Other GPU items checked without a run: the material VS's runtime remap selects run only for attributes
      whose remap is not the identity (uniform branch; at most ~0.5 ms a frame), the material PS's sign decode is
      behind uniform branches, and edram_import (~1 ms) is ~53 single-tile C400 -> D5A0 shadow-depth imports a
      frame that banjo_gpu_edram4_split_tiles no longer splits because earlier splits healed (owner cleared in
      part ~80 a second, drew outside its part ~56 a second).
    - Run 138 (hd138.nro, heal diagnostics): the "cleared in part" heals come from one strip clear of the
      880x880 shadow depth D5A0 (480,0-512,512, the last partial tile column) over scene color C400; the "drew
      outside its part" heals from C5A0/f5:400x720 draws (area 0,0+328x182). About 15,000 tiles a 10 s get
      imported after those heals (edram_import ~1 ms + import9 0.3 ms a frame).
    - Run 139 (ci139.nro, banjo_gpu_edram4_split_clear_inside, A/B target 64): a clear that stays inside the
      owner's part keeps the split. It fired, but the same tiles then healed through the draws instead: imports
      0.9 ms either way, prompts on 30.1 / 29.2 vs off 29.9 / 29.8, end view on 30.7 / 32.9 vs off 27.0 / 33.1 /
      33.1 (camera noise). The fix and the diagnostics were taken out of the tree again; target 64 is free.
    - Run 140 (pp140.nro: masseffect_native_skip_prepass also behind A/B target 64; on = skipped as before, OFF
      = the game's depth prepass drawn): skip_prepass came from Mass Effect, where the prepass went into a 2x
      MSAA view and its depth disagreed with the 1x material pass (black shards, B1). This game's scene is 1x.
      With the prepass the material pass rejects hidden pixels before shading: scene 16.8 -> 15.4 ms at the
      prompts, 14.5 -> 11.6 ms at the end view; fps prompts OFF 31.1 / 31.3 vs on 30.2 / 29.0, end view OFF
      36.1 / 36.1 vs on 31.9 / 32.6. Same picture: end2 (drawn) against end3 (skipped) differs only on edges,
      the moving crane cable and the flags (console-logs/run140/compare_prepass.jpg, diff_x6.png); no shards in
      t0, w12, w18 (drawn halves).
    - Run 141 (to135.nro + block_play140.txt = block_play135 + masseffect_native_skip_prepass = false, no code
      change): prompts 31.0-31.6 fps (run 135: 29.6-30.2), walk 28.5-29.3 (26.9-28.1), end view 36.3 steady
      (29.5-30.6). Play setup from now on: to135.nro + block_play140.txt.
    - Run 142 (run 140's A/B with masseffect_native_stats_pipeline): prompts drawn 2.6 Mfrag / 660 kvert / 300
      kprim (15.1-15.5 ms) vs skipped 3.6 Mfrag / 565 kvert / 260 kprim (16.8 ms); end view drawn 2.3 Mfrag / 448
      kvert (11.6-11.8 ms) vs skipped 3.5 Mfrag / 381 kvert (14.8 ms). The prepass has no fragment stage
      (masseffect_native_no_ps_no_color), so it costs only its ~70-95 K vertices.
    - Run 143 (to135.nro + block_play140 + banjo_diag_scene_scissor_1px, picture broken on purpose): scene 6.7 ms
      at the prompts (15.3 with pixels: pixels ~8.6 ms), 5.2 ms at the end view (11.7: pixels ~6.5 ms). fps
      hardly moves without the scene's pixels: prompts 31.0-32.2 (run 141: 31.0-31.6), end view 36.2-36.8 (36.3),
      the GPU idling 8.5-10 ms / 5-6 ms a frame. So with the prepass the CPU chain is the limit again: at the
      prompts the game's render thread XT@82385C28 is 95 % of core 2 (~30 ms a frame), the executor 25.3 ms a
      Swap (12.9 us a draw x 1972 draws), the decoder 19.9 ms; at the end view 83 % / 19.5 ms / 14.6 ms with
      nothing saturated (the stages wait on each other). 40 fps at 1224/614 needs the render thread's own work
      (game code) under 25 ms as well. Play setup to135.nro + block_play140.txt installed 20:32.
    - Run 144 (block_play140 + banjo_trace_frame_s = 155, banjo_trace_frame_all; console-logs/run144/
      trace_frame.txt, 1952 draws at the prompts): prepass ~616 depth-only draws (mode 5 or color mask 0), scene
      954 draws into C400 (7e3), then ~6 dynamic shadows, each: clear a small rect of the 880x880 shadow depth
      D5A0, 1 caster draw, depth resolve 864x864 to 1237F000, a stencil draw and a light draw (n15019) into the
      scene color. 11 bias copies to 129F0000, of them 4 read (#1 by n4697; then n613; n13000 + n8680; n14487);
      every read copy follows a full-screen draw, so copying only a dirty rectangle would save nothing. 143
      tiles imported in 62 depth-import runs (108 of them at one shadow resolve: the 864x864 resolve pulls the
      scene color's leftover tiles into the shadow depth), already batched into few render passes (10 s: 26.8 K
      runs, 18.2 K passes saved). Two groups of 24 draws (VS n4759, one point in a 16x16 scissor, no color, no
      depth) cost the GPU nothing. n13000 samples with plain Sample() on 1-level RGBA16F / R32F textures
      (anisotropy off): nothing in the source explains its 5x over its bytes; untested without a GPU profiler.
    - 2026-11-29 ~21:00 the owner raised the forwarder's clocks themselves (horizon-oc config.ini, section
      05B78DA816F1F000: handheld_cpu=1581, handheld_gpu=768, handheld_mem=2333) and allowed visual cuts ("cut out
      hdr", "less dynamic shadows"). Cuts go in the game's own Coalesced.ini (TdGame/Config/Xenon/Cooked; the game
      checks its SHA-1, so the block sets mirrorsedge_coalesced_sha1; console-logs/coalesced_set.py edits it;
      install_play.sh INI=<file> uploads it). The owner now has a save: the game boots to the title, then PLUS,
      B (autosave notice), B (Story / Play chapter), B (Training ground) reaches the tutorial's start spot
      (console-logs/drive_static.sh). Run 145 (old menu route) and run 146 (no menu inputs) went wrong on that
      save. Same route, 10 s windows (stand / turned right / after a 3 s walk), 1581/768/2333:
        run 147 stock ini (to135):                                36.8-37.3 / 36.1-37.4 / 36.1-37.2 (GPU 99 %)
        run 148 cut145 (Bloom, QualityBloom, DOF, LightEnvironmentShadows off): 41.4-42.8 / 41.6-42.1 / 46.7-48.0
        run 149 cut148 (cut145 + MaxShadowResolution=256, ShadowTexelsPerPixel=1): 41.4-43.7 / 42.3-43.8 / 45.8-48.0
      The GPU was the wall at 768 (99 %); with the cuts it drops to ~79 % and the CPU chain sets the ceiling again.
      Loading into the level still dips to 24-31 fps for ~20 s. The screenshots show no change from cut148 beyond
      the missing bloom glow. Play setup since 21:36: ic147.nro (to135's code; icon = the XEX's title image, XDBF
      image 0x8000, scaled to 256x256; author etonedemid) + block_cut148.txt + coalesced/cut148.ini.
    - Runs 150-156 (2026-11-29 evening, 1581/768/2333, cut148). Tutorial walk (drive_walk.sh, run 150): 42-49 fps.
      The owner's save unlocks only the Training ground under Play chapter. A test New game (Training area, pause
      menu "skip tutorial") reaches the Prologue and leaves a "Continue" checkpoint there ("Financial district
      13:58"); drive_pro.sh uses it (stand 20 s, three 90-degree turns). The owner's own save: save_backup/.
      Prologue, cut148 (run 152): 24.5-34 fps, city view 26-27; 2157-2186 draws a frame. Decals off, DetailMode=1
      and DynamicShadows off (run 151) change neither the draws nor fps there. Thread CPU (run 153 + profiler):
      core 0 held Main XThread 52.7 %, XT@82829F18 19.3 %, "thread" 14.3 %, XMA 7.9 % and small ones (~98 %), so
      the game thread starved and the render thread slept 16 % in its command loop (sub_82371F78) waiting for it.
      switch_thread_cores with XT@82829F18 on core 3 (with the ring decoder), XMA on core 1 and "thread" on core 1
      (run 154): 31.7-35.1 fps, city 32.7-33.8 (+25 %); the render thread is then 98.6 % busy (the wall). Run 156
      (XMA on core 3, "thread" back on core 0, the executor alone on core 1): 32.0-35.7, city 32.9-35.1, executor
      10.5 us a draw (11.4 in run 154). Run 155 profile (run 154's layout): the render thread's top function is
      Direct3D's query GetData sub_8280D270 (12 %) plus its caller sub_827AC7A8 (6 %), which spins on GetData
      while it returns S_FALSE: UE3 waits for each occlusion query until the ring executor (a frame or more
      behind) has passed it. The ring's OcclusionQuery() writes a fixed "1000 samples visible", so the waiting
      buys nothing.
    - Runs 157-160 (cores156 layout). PercentUnoccludedRequeries=0.0 ([Engine.Engine], occ157.ini): queries per
      10 s only 264k -> 250k (two EVENT_WRITE_ZPD each: ~380 queries a frame), fps unchanged. The GetData override
      (banjo_hot_shard_5.cpp, mirrorsedge_query_instant, qi159.nro; A/B target 72 in run 159): it runs ("first
      1000"), no measurable fps difference in this layout (the spin had shrunk once the game thread got its own
      core); kept on. Run 158 profile: render thread 99 % running, 79 % game code, 18 % Direct3D (827F0000-
      8282FFFF), 3 % host; top sub_8278B508 10.2 % (UE3's CPU skinning into 44-byte vertices, with a cloth merge
      path; the hot part is its own VMX loop, its callees have ~no samples). Run 160 (the deferred recording
      worker on core 3, banjo_deferred_core = -1): identical to run 156 (33.5-35.5, city 33.1-34.7); render
      thread 98.6 %, Main XThread 67 %. The render thread alone sets the frame: 2111 draws a Swap in the city view,
      ~13.7 us of render-thread time a draw; 40 fps needs ~11.8.
    - Run 159's A/B never switched: banjo_ab_target was .range(1, 70), so 72 fell back to the default (1); the
      range is 1..80 now. Run 161 (mirrorsedge_query_fixed = 0, every query answered "0 samples", a ceiling
      only, the picture breaks): ~400 draws a Swap, ~50 fps, render thread ~60 %: real occlusion culling is worth
      the whole gap to 40 fps if it hides a fifth of the city's draws.
    - Real occlusion (mirrorsedge_occlusion_real, me/mirrorsedge_occlusion.h; oc162.nro): the query's box draws
      (skipped before as dead draws) are drawn inside Vulkan occlusion queries (targets: 4096 a slot, reset at
      the slot's start); each pair's result goes back tagged (first tile record, decoder Swap count) and is
      matched on the render thread to the batch issue (FOcclusionQueryBatcher sub_827AD248 hook in shard 4,
      tagged with g_banjo_game_frames). Per primitive (hash of its 24-byte bounds) the latest result is kept;
      GetData (shard 5) answers 0 only when every primitive of the pending batch was last seen hidden within 8
      frames, otherwise the ring's 1000. 0 = off (unchanged), 1 = counted only, 2 = Unreal reads it (A/B 73).
      Run 162 (mode 2, A/B 73, 23:2x): Atmosphere fatal 2011-0102 in pcv (010000000000001A) during the
      Prologue's load, before the query code had much to do; the same pcv fatal happened once in run 36 without
      this code. nxdbg reboot does not get out of it (the owner has to press POWER; bpc lives in pcv too).
      The log (read after the reboot) shows the occlusion feedback working in play: 53252 results matched,
      29756 of 87939 GetData answered 0, ~1540 draws a Swap in the first half-window. Cause of the fatal:
      0xCC0B = module 11 (sf::hipc) description 102, ResultOutOfSessionMemory: pcv could not take one more
      session. The game opens pcv sessions itself: banjo_gpu_boost's apm request and its EMC watchdog
      (switch_apm.cpp, from switch_perf.cpp's 1-s step: clkrst sessions every second for the first 20 s, then
      every 30 s). Run 36 died 17 s after launch (inside the 1-s window), run 162 ~92 s after launch (tick 90).
      With horizon-oc setting the clocks per title the apm request does nothing; the play and test blocks now
      set banjo_gpu_boost = false (run 163 on). Clocks lowered at the owner's word to 1224/614/2333
      (clocks/config_me_1224_614_2333_b.ini; Atmosphere's fatal_auto_reboot_interval was already 0x3000).
    - Runs 163-165 (2026-11-30 00:05-00:35, 1224/614/2333, banjo_gpu_boost = false: the clocks read back
      1224/614.4/2333, horizon-oc sets them by itself; no pcv fatal in three ~5-min runs). Occlusion feedback
      A/B (target 73) in the Prologue: on 1800-1900 draws a Swap vs off 2100-2190, 27.4 vs 26.8 and 30.0 vs
      28.9 fps; the render thread 96-98 % either way. The wall view (~650 draws) is GPU-bound at 38.5 fps
      (25.9 ms a Swap at 614 MHz); the city view needs ~26-27 ms of GPU work as well, so at these clocks 40 fps
      there needs both ~30 % less render-thread work and ~7 % less GPU. Matching: 40 % of the results found no
      issue; a 16-issue history changed nothing (0 past it); records never move between query objects; the
      logged misses show the decoder's Swap count one ahead of g_banjo_game_frames (a result tagged F belongs
      to the issue of F - 1), so the d = 0 "matches" were mostly the next frame's batch. oc166 learns the
      offset (votes from results that fit one offset only).
    - Run 166 (oc166, offset learned): it stayed +1, still 31 % unmatched (the offset is not constant: a query
      batched every other frame fit 0); fps as runs 163-165 (+3-5 %).
    - Levels without a save (2026-11-30): Unreal's command line is the Xbox launch data ("dummy " + the data,
      sub_828500E0 via XGetLaunchData), and the port takes the launch data from relaunch.bin beside the NRO
      (xam_info.cpp, read once and deleted). console-logs/install_play.sh RELAUNCH=<url> writes it;
      drive_level.sh / levels_tour.sh drive a map. A bare map name starts it with the default game type (the
      player takes no input); "<map>?game=TdGame.TdSPStoryGame" starts the chapter in story mode. Story maps:
      Edge_p (Prologue), Escape_p, Stormdrain_p, Cranes_p, Subway_p, Mall_p, Factory_p, Boat_p, Convoy_p,
      Scraper_p, Tutorial_p; time trials TT_*_p.
    - Occlusion feedback breaks the picture: Escape_p in story mode with mode 2 (run 169) drew black voids
      where buildings belong (only a building's orange wrap left, a sign floating over a dark block); mode 0
      (run 168) and mode 1 (run 170: the boxes drawn and counted, Unreal reads "visible") are clean. So the
      wrong part is the answers (results credited to the wrong issue), not the box draws. Left off
      (mirrorsedge_occlusion_real = 0) until the issue identity is exact (e.g. carry an issue id through the
      ring instead of frame numbers).
    - Level tour 171 (2026-11-30 01:10-01:46, oc166, occlusion 0, cut148.ini, clocks 1224/614/2333, story mode,
      start view only: the player takes no input in a direct load, the title screen's "press START" binds the
      pad). Start views render right in Escape, Stormdrain, Cranes, Subway, Factory, Boat, Convoy and Scraper.
      Tutorial_p came up all white (likely the opening fade, which waits for that missing input; the menu route
      to the tutorial is clean, runs 140-148). Mall_p aborted at start-up on a shader library read error (an SD
      read, the entry itself is fine: tour 173 with the retry reruns it). fps / draws a Swap / render thread:
      Escape 49.1 / 1265 / 98 %, Tutorial 37.0 / 1845 / 98 %, Cranes 35.2 / 2250 / 97 %, Scraper 34.7 / 2852 /
      87 %, Convoy 33.9 / 1962 / 99 %, Stormdrain 32.3 / 2570 / 81 %, Subway 30.0 / 2385 / 92 %, Boat 29.8 /
      2500 / 82 %, Factory 28.8 / 2650 / 98 %. Below 35 the render thread (~11 us a draw) or the GPU (render
      thread under 90 %) sets the frame; 35 everywhere at these clocks needs ~20 % fewer draws or the owner's
      1581/768 clocks back.
    - Shader::Spirv (masseffect_shader_library.cpp) now retries a failed library read 3 times (clearerr, 50/100/150
      ms) before it aborts (sr173.nro).
    - Tour 173 (sr173, same settings): Mall_p loads, rooftop start view renders right, 37-42 fps at ~790 draws a
      Swap (render thread 66-75 %). Play setup 02:03: sr173.nro + console-logs/block_play174.txt + cut148.ini,
      the owner's save restored (install_play.sh SAVE=<file>; it also deletes a relaunch.bin left unread), game
      at the title with the virtual pad detached.
    - Exact occlusion identity (sq174.nro, 2026-11-30 ~02:20): run 169's Escape counters showed why the answers
      were wrong: of 933k results only 307k matched, 389k found no issue at the frame the offset said and 237k came
      from records never batched. Results are now matched by count, not frame: the batch hook (shard 4) reads the
      returned query's first tile record (+0x1C) and numbers that record's issues; the renderer numbers each
      EVENT_WRITE_ZPD end per record (OcclusionMark, every end counted, kept or not); the k-th result belongs to the
      k-th issue. The frame lag only checks it (outside -2..6 the record is dropped for good: never culled). The
      10-s report gives the lag histogram and the records that lost step.
    - Tour 174 (sq174, mode 2): it fails at once. The renderer counts more ZPD ends per record than the game
      batches issues (e.g. result 2 vs 1 issue at frame 448), so 238 (Escape) / 479 (Factory) records lost step and
      only ~0.2 % of results matched: nothing culled, no voids, Escape 47.5 fps, Factory 25.8 (28.8 with mode 0:
      the box draws cost GPU). Next: find what else ends a ZPD on the same record (tile passes replaying the
      range? the "indirect buffers run" repeats) before counting, or tag through the guest. Play stays mode 0.
    - Audio stutter (2026-11-30, run 175): in play, 400-530 of ~1950 audio frames per 10 s were requested with no
      data (rex_profile.log "requests without data"; run 163). Core 3 (the system core) had 0.4 % idle: the ring
      decoder (0x2C, 33 %), the XMA decoder (0x2B, 8.5 %) and XAudio's supervisor thread XT@82829F18 (it waits for
      the render driver's event, processes the voices and releases its peons' semaphore) at the game threads' 0x3B,
      the lowest there. The base raises the supervisor through Banjo's XAUDIO symbol hooks, which this game does not
      map. Fix, toml only (console-logs/block_audio175.txt): switch_thread_priorities = "@82829F18=0x2B" and the
      XMA Decoder on core 0 (0x1). Factory: 0 frames without data for the whole run, core 3 idle 11 %.
    - 30 fps lock (2026-11-30, runs 177-183, goal "stable 30 fps"; clocks stay 1224/614/2333): the game flips every
      2nd refresh (mirrorsedge_present_interval = 2), the guest's vblank comes from the display's vsync event
      (banjo_display_sync, banjo_vblank_from_display), the XAudio supervisor at 0x2C (@82829F18) for 0 underruns.
      09:33 the owner chose mirrorsedge_swap_frames_ahead = 1 (one frame less input delay, ~4 % fps). Play block:
      console-logs/block_play179.txt. Escape (run 183) 30.00 fps, 600 of 600 images 2 refreshes apart. Run 186
      (the owner playing Escape): 30.00 standing (~1090 draws), 25-29.7 while running over the rooftops (1800-2300
      draws a Swap): the ring executor costs 13.2 us a draw, 30.4 ms a frame at 2300. Fewer draws (occlusion) is the
      lever.
    - Occlusion records keyed 64 records off (pa179): the query's end-record slot holds a CPU address in the
      0xE0000000 view (4 KB pages), whose physical address is (addr & 0x1FFFFFFF) + 0x1000 (xmemory.cpp
      PhysicalHeap::GetPhysicalAddress); the ring's EVENT_WRITE_ZPD has the physical one. Runs 162-176 missed the
      0x1000 (banjo_hot_shard_4.cpp).
    - Query ends lost to a race (run 186, fixed in pa187): the executor told an end from a begin by D3D's sentinel
      0xFFFFFEED in the end struct, read when it runs, a frame or more behind the game. When the game ended the same
      query again before the earlier end was executed, that execution's memset wiped the newer sentinel, the newer
      end read as a begin, and the record's ends were numbered one short from then on. Results then went to another
      issue's primitives (12770 GetData answers of 0 in run 186: the owner saw buildings vanish for a frame), until
      the lag left -2..6 (587 records lost step, 2.53 M of 2.57 M results dropped). Now an end is also the address
      0x20 below the begin just seen (begin = record + 0x20, end = record + 0, run 176's ZPD lines); the 10-s report
      counts "ends without their sentinel".
    - Run 187 (pa187, mode 2): Escape 404783 of 405472 results matched, 0 out of step, 0 records lost, 1186 ends
      without their sentinel; start view 1090 -> 680 draws at 30.00. Factory 1044115 matched, 0 lost, 11222 ends
      without their sentinel; start view ~1700 -> 423 draws at 30.00, the owner's play 450-950 draws at 28.7-30.0
      (it was ~28 at ~2600 draws). The owner: "some objects don't load in time and light sources get disabled" (the
      results' latency).
    - Wider query boxes (pa188, console-logs/block_occ188.txt): the batcher hook grows each box's extent to
      extent * (1 + mirrorsedge_occlusion_margin_pct / 100) + mirrorsedge_occlusion_margin_units (30 % + 100 by
      default) in the caller's stack copy (sub_827AD248 copies the 24 bytes; restored after). sub_827AC7A8 (r5 = the
      view) tests a box only when it lies wholly beyond the view's near plane (flag at view + 504, plane at +508..+520),
      so the growth is cut to what still keeps that (Widen): the camera is never inside a tested box. Play setup
      10:49: pa188 + block_occ188 + cut148.ini. The owner's pa188 play (play188/renut_264.log): all results matched,
      but only 45 % of GetData answers hidden (69-75 % with the game's boxes); 1350-1960 draws at 26-28 fps.
    - pa189 + block_occ189 + coalesced/cut189.ini (owner 12:00: "can you not occlude big objects like buildings?
      don't occlude light, make light lower res, disable dynamic shadows"): a primitive whose largest half-extent is
      >= mirrorsedge_occlusion_big_units (1000) or <= _small_units (48, standing in for lights, glows and flare
      sources: there is no class check) puts key 0 in its query, which AllHidden never answers hidden. cut189 =
      cut148 + DynamicShadows=False + TEXTUREGROUP_LightAndShadowMap LODBias=1 (lightmaps and shadowmaps at half
      size); SHA-1 dfe62f9e... in the block. Play setup 12:02.
    - What sets the frame in play188's slow windows (10:53:38-10:55:00, 1350-1960 draws, 21.6-28.5 fps): all three
      stages sit near 33 ms. Render thread XT@82385C28 65-80 % of core 2 (~29 ms a frame at 1900 draws; GetData is
      answered at once, so that is work, not a wait on the GPU); executor 24-27 ms of work a Swap (14-18 us a
      draw), the decoder 14-18 ms plus 14-18 ms waiting for the game (WAIT_REG_MEM); GPU busy 25-28 ms (scene
      13-14, scene_no_z 4.5, copies 1.4, edram_alias 5-8) with an 8-12 ms gap. ~400 query pairs a frame (each one
      box draw, counted in the draws). From 10:54:20 a new EDRAM pattern starts: C400/f3 -> depth D5A0/f0 560x720,
      ~10 small color->depth transfers a frame, plus a whole-screen C2D0/f3 -> f2 resolve about every other
      frame; edram_alias rises 2 -> 5.5-7.8 ms. Small regions of a 560x720 depth target look like per-object
      shadow depths, which cut189's DynamicShadows=False should remove (to be measured with pa189). The game
      thread's ticks ([ticks]) follow the same windows: 30-36 ms in the 30 fps ones, 36-45 ms for 100-132 of ~280
      ticks in 10:54:31-10:54:52, so the right stick's uneven speed is these slow frames.
    - Texture binds without ioctls (pb190, tools/nvk/nvk_pool_kind.patch + console-logs/block_pb190.txt): in play188 the
      binding thread spent 2.8-4.3 ms per vkBindImageMemory (worst 18 ms) for 100-230 new textures per 10 s,
      and the ring waited 100-340 ms per 10 s for it (single waits up to 17 ms: the 60-80 ms frames). Each bind
      into a pool slab reserved a VA for the plane and mapped the slab's range into it with GENERIC_16BX2
      (nvk_image_plane_bind). Patched NVK: nvk_switch_next_memory_block_linear() makes the next
      vkAllocateMemory on that thread map the memory's own VA with GENERIC_16BX2 and flag it
      NVKMD_MEM_VA_KIND_ONLY (layout.valid stays false, so other kinds can still alias it); a plane of that
      kind then binds at the slab's VA + offset with no ioctl, any other kind (pitch included) gets its own VA
      as before. masseffect_native_textures_pool_block_linear (default false) asks for it in CreateSlab.
      Objects nvk_image.c.o, nvk_device_memory.c.o and nvkmd_switch_nvkmd_switch_dev.c.o rebuilt from
      builddir-switch's compile_commands.json and replaced in dl/nfscarbon/out/mesa-sdk/lib/libvulkan.a
      (before: libvulkan.a.orig_poolkind). Built 12:24 (console-logs/pb190.nro/.elf, build_pb190.log); not yet
      run on the console. Test plan: NRO=pb190.nro BLOCK=block_pb190.txt INI=coalesced/cut189.ini bash
      levels_tour.sh tour190 Escape_p Factory_p (compare with tour187; the "C3 new textures" line should show
      binds in microseconds).
      Run 190 (tour190_Escape/renut_266.log, 12:31): the first slab's vkAllocateMemory failed ("allocate memory
      failed: invalid argument"): nouveau_horizon_memory_layout_valid rejects an open layout (valid = false) that
      names a kind, so the pool switched itself off and every texture took a dedicated allocation (the ring spent
      1.8-4.2 ms creating each one). Fixed afterwards in nvkmd_switch_dev.c (an open layout gets pte_kind 0 and
      tile_mode 0; only the memory's own VA keeps GENERIC_16BX2) and the object replaced in libvulkan.a again;
      the fixed driver is in console-logs/pb192.nro (12:53) and has not run. Escape still held 30.00 fps in every window after the load (2-7 Swaps over
      36 ms per 10 s, longest 38.7 ms). Factory ran but its log was not fetched (the game could not be closed);
      the console was then left to the owner ("stop touching the console"), state unknown.
    - Texture-bind hitches (run 186): frames of 60-64 ms when new textures arrive are the ring waiting 9-20 ms for
      the binding thread; vkBindImageMemory averages 3-5 ms in play against 261 us for the first 64 at start-up
      and ~1.1 ms while loading. Not CPU starvation on core 0 (only the audio threads, 0x2B, are above the thread's
      0x2D there). Test queued: the ring decoder off core 3, which the system's services share
      (console-logs/block_bind188.txt).
    - "Right stick sometimes slow, sometimes fast" (owner, run 186): the sticks pass through unscaled and the
      render thread's Swaps are 33 ms apart (longest ~38), but Unreal turns by stick x the game thread's DeltaTime.
      pa187 logs that thread's tick spacing as the gaps between player 1's pad reads ("[ticks]", every 10 s).
    - Black back wall of the RPA elevator (Escape, run 180 shots t1-w1): the wall and its handrail are drawn, the
      surface is black, the sun's lens flares sit on it (they show through walls anyway while occlusion answers
      "visible"). Looks like a window or reflection whose source image is not produced; needs a capture from inside.
      Ruled out from run 180's log (renut_252): occlusion was off (mirrorsedge_occlusion_real = 0), no draw was
      rejected, and "draws dropped by predicate" are the other tile bins' packets (bin_select & bin_mask, Type3),
      not lost geometry. Only one shader object missing from the library (vs_7f5d2be61a5c2253).
    - Test tools (console-logs): install_play.sh checks the HOME menu is up before HOME (at_home: dark bottom band
      and the "N / 56" counter) and retries the close; ALBUM_DIR= fetches the owner's album shots, SAVE_FETCH= the SD
      save; drive_legs.sh / drive_menu.sh drive to the training ground / main menu for in-run A/B shots. nxdbg get
      cannot read the running game's log (the open file gives an I/O error): fetch it after the close.
    - Switch text and buttons (2026-11-30, the owner: "replace ingame text about xbox 360 so it says Nintendo
      Switch? and replace controller glyphs?"). Both at run time, nothing of the game's in the repository:
      `mirrorsedge_switch_text` rewrites TdGame/Localization/Coalesced.<lang> as the game opens it
      (rex::filesystem::SetContentPatcher; the guest sees the listing's size, so the file keeps it: blank and ';'
      lines go, newlines pad) and puts its SHA-1 in the ini table. Not the PS3.<lang> sections (never shown; in
      Spanish they leave no room). Host check: every language keeps its size and parses (int 2 places, deu 2,
      fra 2, esn 8, ita 3, rus 7). `mirrorsedge_switch_buttons` swaps the button font's two pages
      (UI_Fonts_XboxButtons, 256x256 DXT5, XXH3 0x3438966445e8b2d0 and 0xf5aaebd1a2061a7f of the untiled host-order
      base) for Xelu's Switch glyphs (tools/me_switch_buttons.py -> app/src/me/mirrorsedge_switch_buttons.inc),
      face buttons by position, A/B and X/Y cells swapped when input_xbox_layout is false. Run 191 (swtext191.nro,
      block_occ189, renut_282): "Coalesced.rus: Xbox 360 -> Nintendo Switch in 7 places", the autosave notice says
      "Nintendo Switch", the large page matched and the prompts show the Switch's B / Y / A; texture pool ON, save
      unchanged. Left: "START" in the title's text and the Xbox 360 controller picture of the Controls screen.
    - The Controls screen's picture (TdUIResources_Xbox.360Pad in Startup_<lang>: 1024x1024 DXT5, the pad and the
      lines to the labels' brackets, XXH3 0x66d4d38df387ff25) -> switch_pad.dds beside the NRO
      (`mirrorsedge_switch_pad`), made by tools/me_switch_pad.py from the owner's photo of a Switch OLED (Nintendo's
      product shot: kept out of the repository and releases) with the brackets redrawn and new lines to the Switch's
      buttons (face buttons by position). console-logs/install_play.sh PAD=<file> uploads it.
    - Pop-in (owner 2026-11-30 evening: "i see objects popping infront of me, can we not preload them so they don't
      have to stream off SD?"). Not the SD: in forward play the game reads ~2 MB/s of new texture mips from the .tfc
      files (128 KB reads, 0 % repeated until a checkpoint reload, play188 10:52-10:53), so neither a read cache nor a
      preload changes what is drawn; the culled objects are in memory already. Occlusion (mode 2) answers from
      results 3-6 frames old, so what an occluder's edge uncovers shows up that much later. A fixed margin covers a
      fixed distance, but the uncovered part is an angle: mirrorsedge_occlusion_margin_depth_pct (default 15) adds
      that share of the box's distance beyond the near plane to its extent on every axis (Widen). The 10-s report
      now has "issue to result 0..15 frames" (render frames from an issue to the frame its last result is taken).
      Memory, for a later preload: on the console the NRO runs on hbloader's heap (about 3.1 GB, not
      __nx_heap_size's 1 GB), and NVK takes GPU memory from the same heap (memalign + nvMapCreate); peaks in play
      ~800 MB GPU + 506 MB guest + ~110 MB code. A chapter's packages and .tfc are 200-480 MB.
    - Pitch black after a while in a level (owner, build 193): the 2D descriptor heap (kCapacityHeap, 4096) filled at
      ~2048 live textures and ReserveSlot gave slot 0 (black) to every new texture. Now 16384 (heap194.nro).
    - Lens flares and glows through walls (owner, build 194): mirrorsedge_occlusion_small_units (48) exempted them from
      occlusion; with the distance margin they can be culled again, so the default is 0 (block_occ195).
    - Glows through closed doors, cars and crates (owner, builds 197-199: the cop light on a loading door in
      Stormdrain's yard; still there with every margin 0 and with occlusion only for boxes under 200 units).
      where200.nro counted a frame's depth-writing draws around the query boxes: all boxes in one block after 70-300
      and before 110-440 more (Stormdrain alley 516 / 1120). UE3's depth prepass (sub_827306C0, per view) draws only
      the occluder meshes big enough on screen and this game issues the queries (sub_827AD360) at its end, so a glow
      behind a movable mesh tested against depth without that mesh. The engine also has the other order:
      sub_82731360, after the base pass in sub_8272FBF0, issues them when renderer + 172 is 0; +172 is "use the
      depth prepass" (1 from the constructor sub_8272CDA8) and gates the prepass draws and their queries together, so
      clearing it (after201) dropped the prepass too (depth-only draws 516 -> 4; the prepass saves the scene 3+ ms,
      run 140). mirrorsedge_occlusion_after_base (after206, banjo_hot_shard_5.cpp): +172 stays 1 through the prepass
      with each view's +1656 set (sub_827AD360 returns while it is set), then +1656 back and +172 to 0. Measured: the
      boxes after 1650-1670 depth-writing draws (450 of them the prepass) and before 10; results all matched; same
      picture. Escape start 1050 draws either way (nothing movable in front there), Convoy start 1700 vs 1720.
      Settings tried on the console the same day (Stormdrain alley / Escape start, all 30 fps): off 1266 draws at
      Escape; lights-only (block_occ203b: big_units 200, no margin) 1050; full (block_occ203c = block_occ195: margins,
      big 1000) 1100 at Escape and 1550 vs 1765 in the alley.
      At the yard itself (console-logs/yard_burst.sh: `Stormdrain_p?LoadCheckpoint=Container` starts at the red EXIT
      door, ZR kicks it open onto the yard, then a screenshot burst while the police cars arrive; yard_glow.py counts
      the blue light's pixels per frame): with after206 the glow was still on the closed loading door with no car in
      front, also with big_units 0. The real cause: results were kept per bounds hash (BoundsKey), and a moving
      primitive's box is a new hash every frame, so it never read hidden (the result is ~4 frames old). A car driving
      behind the door, and every animated character, was never culled. Now the key is the primitive's
      FPrimitiveSceneInfo (InitViews' r23, whose bounds at +16 are the box; checked by origin, else the bounds hash:
      "keyed by primitive N / by bounds 0" in the yard), and a moving one's box grows by its last frame's motion x 5
      (at most 400 units) so it shows up in time coming round a corner. Same burst: no glow on the closed door; the
      glows left are on cars whose light bar is in view. Popping: hidden -> visible changes (a primitive drawn late,
      at most) 0 through the door kick and the walk in, 400-760 per 10 s once the cars arrive, the same with the
      queries after the prepass (R1 / R2). Play setup: reveal214.nro + block_occ203b.
      Test runs only: input_switch_ignore_handheld (SDK switch_input_driver.cpp) leaves the handheld controls out,
      so the virtual pad (No1) is player 1 in a direct map start. The owner's Joy-Cons do nothing while it is set.
      By eye (console-logs/pop_check.sh, pop_sheet.py: 8 turns with a screenshot during each turn and one 1.5 s after,
      then a walk; play214 + lights-only vs occlusion off, same inputs): Escape start and the Stormdrain alley show the
      same objects in every pair, also mid-turn as the alley's corner uncovers the passage (barrel, crates). 30 fps in
      all four runs; draws per Swap 1045 vs 1260 (Escape), 2300 vs 2580 (alley). Then the yard (PRE=kick: through the
      red door first) and pop_batch.sh at Stormdrain Gate1, Chute2, Construction, the Prologue (Edge_Start), Cranes
      (SP03_Start) and Subway (Start_Point_subway): no object missing with occlusion on in any pair. The only
      differences are glows that occlusion off shows through walls and on hides: police lights through the drum's
      concrete at Construction, a room's lamp flare on the wall beside a closed door at Subway. All 30 fps once loaded;
      draws on vs off: yard (turning) 1360 / 1870, Construction 2170 / 3150, Gate1-area 940 / 1300, Prologue 334 /
      399, Cranes 1860 / 2010.
      Not reproduced: "approximately half of characters meshes are transparent" (owner, 2026-11-30 after Escape and
      Stormdrain). Drawn whole: Jacknife (Stormdrain ChaseJK), Faith's own body, the helicopter gunner at Escape's
      Chase checkpoint (the sky through the cabin is its open doors); the SWAT there came only through a dark doorway.
      Escape's Office, Avenue and Plaza checkpoints start in empty rooms or lifts.
    - Builds: the LTO link runs 12 LTRANS jobs and incremental LTO (-flto-incremental in the build folder's
      lto-cache/, -flto-partition=cache): full link 2 min 48 s (was ~6 min), one-file rebuilds 28-34 s.
    - Disc Read Error after a game update (owner's friend: a cut Coalesced.ini with a toml lacking its checksum): the
      Coalesced.ini SHA-1 in the game's table (0x8316002C) now comes from the ini on the card itself
      (MirrorsEdgePatchCoalescedHash); mirrorsedge_coalesced_sha1 only when the file can't be read.
    - Game files in system memory (owner: "allow moving game files to NAND (check for space)"): the launcher's Move to
      system memory copies game_root to nand:/mirrorsedge-nx/game_root (BIS User mounted as nand:, 2 GB kept free)
      and the game mounts it too and prefers it (renut_app.h). First console run closed at start: Runtime::SetupVfs
      ran std::filesystem::absolute on it, and libstdc++ sees no root in "nand:/...", so it put the current folder in
      front and exists() threw; device paths are now taken as they are (nand197.nro). The launcher's first copy failed
      the same way: fs::relative (canonical) on sdmc:/ paths gave empty names, now a prefix cut.
    - The legs fix's SPIR-V walk (me_exact_vertex_spirv.h, banjo_native_vs_exact): the SPIR-V grammar puts the result
      ID at spirv[i+2] for every arithmetic op used here — OpFNegate 4 words [header][Result Type][Result][Operand],
      the binary ones 5 words — so the original spirv[i+2] was right and build 200's "fix" to spirv[i+words-1] put
      NoContraction on the last operand instead (build 200, owner: "still transparent" and "stutters when objects pop
      in, even rotating in place"). Build 201 restores spirv[i+2] (sha1 2ba014d7ef352f51718d78145ba34d3724ddcb0b,
      deployed over MTP, verified by reading the card's copy back; not run yet). The pipeline cache tag does not
      carry the SPIR-V change (the package body on disk is the same and the epoch only has the vs_exact bit), but the
      driver keys cached pipelines by SPIR-V contents, so the stale entries only miss and recompile.
    - See-through feet and hands (2026-12-17, build 204): reproduced with switch-debug (console-logs/see_through,
      the owner's save: Stormdrain corridor, look down, 4 shots): the trouser cuffs and shoe tops torn in every run.
      No change from banjo_noncpu_enhancements = false, masseffect_native_zcull = false or build 203's skinned
      prepass skip; mended by masseffect_native_skip_prepass = true (noprepass/) at a cost of ~1.4 fps (28.6 against
      30.0 in the same view). Build 204 keeps the prepass and pushes its depth away from the camera instead
      (masseffect_native_prepass_bias_constant 2048 / _slope 2, sign from the draw's zfunc; the skinned skip now off
      by default): feet whole (b204/), frame rate as with the bias off in the same look-ahead view (28.9-29.2 vs
      28.8, b204_bias0/). The emulated renderer (masseffect_renderer_native = false, gpu_plugin = "xenos") dies
      ~25 s in on the console, so it gives no A/B. switch-debug here: sLaunch has no nxdbg close; HOME, X opens the
      running title's options with "Close game" first, A (the game runs under sphaira's title 05076ede2bcc9000).
    - Lower resolution (2026-12-17, owner: "make lower res work"; builds 205-209, console-logs/lowres): any
      ScreenPercentage below 100 (75, 80, 85) gave a white 3D picture, title and menu included, also with every
      enhancement off, mirrorsedge_msaa_1x off or masseffect_native_skip_dead_resolves off. Frame traces: the last
      full-screen pass (VS n19357 / PS n21947) samples the LDR scene colour 12658000, which at 100 % the tone-mapped
      picture is resolved into first and at 75 % is never written. The game's own choice: D3DDevice_Resolve is
      sub_82803AA0 (mirrorsedge_log_resolves_s logs its calls with their caller chain), the copy comes from 828FF9B0
      in the last post-process effect, and sub_8239C528(view) ("upscale follows": +364 set, +360 below the percentage
      constant at 821CED38, +412 clear) sends that effect down a path without the copy. mirrorsedge_upscale_resolve
      answers 0 to its three callers in that effect (828FE9C8, 828FF760, 828FF99C): the 100 % path with the 960x540
      view, and the upscale pass has its picture. A new hook needs tools/direct_calls.py --redo --gen app/generated
      (the Switch build runs no codegen, and calls to unhooked functions are __imp__ calls that bypass a hook).
      Guest video mode 960x540 (video_mode_width / _height) is no way round: the game keeps 1280x720 scissors.
      Play at 75 % (play75/): the Stormdrain corridor looking ahead 30.00 fps, 0-7 frames over 36 ms per 10 s,
      against 28.9-29.2 and 77-120 at 100 %.
    - Water band at 75 % (2026-12-17, owner: "Fix the water band"; builds 211-215, console-logs/water): the title
      screen's water had a dark band across its reflection. The reflection is a scene capture, drawn at 960x540 like
      the main view and copied into its 1280x720 texture by sub_826023C8 (UE3's DrawDenormalizedQuad) from 827E642C:
      scaled up and centred at -160,-90 (the frame trace's new "pos ... raw" vertex dump of extent-proven quads). The
      water's shader reads it with the main view's 75 % screen mapping, so it wants the picture unscaled in the top-left
      960x540: scaled up at 0,0 (build 212) the water went fully dark, 1:1 at 0,0 (build 214) it matched 100 %.
      mirrorsedge_upscale_quad_origin (on): a quad that scales a smaller source up from 0,0, placed at exactly minus
      half the size difference, is drawn 1:1 at 0,0. Ruled out on the way: the three upscale-check overrides
      (mirrorsedge_upscale_resolve_sites, a test mask), the renderer's area shortcuts (util_height_memo,
      pass_area_util, edram4_area_rect, partial_resolve_inside, restore_area_util). Build 215 in Stormdrain: 30.00 fps.
    - Deploy automation: tools/deploy_card.sh [build number] [--no-build] — builds app/out/switch-pgo-use, uploads
      over kio (kioclient cp to a temp name, the old NRO moves to /tmp/opencode, the new one moves into place),
      reads the card's copy back and compares the sha1, then refreshes test-builds/G-build<N>/. kio is the only
      path that handles the ~100 MB NRO: mtp-sendfile loses the parent folder, nxdbg get refuses files over its
      size limit (101679987 bytes: "err size"), mtp-getfile needs kiod6 killed first and is flaky, and sphaira's
      FTP server was not listening on 5000 despite the app running (2026-12-14).
    - See-through legs, shoes and hands, take 2 (2026-12-17, build 216; owner: "you fixed nothing", their album shot
      of a torn right shoe in a bright level; console-logs/see_through/trace215b, b216, arms216): build 204's prepass
      margin only reached mode-5 draws. A frame trace looking down at Stormdrain shows Faith's legs and shoes (index
      counts 474 / 13743 / 1917) get their depth from a depth-only VS (n1913) drawn into the base pass's mode-4
      colour+depth target with RB_COLOR_MASK 0, and their colour from n1122 / n8197 tested GEQUAL against it; the
      first-person arms (14901 / 5727) go the same way (n19031 in a mode-4 target, then n11738 mask 0), and their
      lighting passes (n8760 / n15495 / n22499 / n21392) test without writing with yet other shaders.
      masseffect_native_pass_bias_sets (default 7) applies masseffect_native_prepass_bias_* (2048 / 2) on scene
      targets (screen-wide pitch, not rectangles, zfunc LESS/LEQUAL/GREATER/GEQUAL): 1 mode-5 draws away (as
      before), 2 depth-writing draws with every colour write off away, 4 depth-tested draws without depth writes
      (lights, decals, translucency) toward the camera. depthBiasEnable is in the pipeline key, so bit 4's draws
      compile new pipelines once. Result: shoes and trouser cuffs whole in all four look-down shots (215 had the toe
      caps and the right shoe torn), the left arm's shirt sleeve is back, title water unchanged; Stormdrain walk
      30.00 fps, the look-ahead stretch 43 frames over 36 ms (longest 36.8 ms; 215: 24 + 12, longest 41.2 ms).
      Not checked: NPCs, decals (the owner's flickering graffiti), the bright level of the owner's shot.
4. The base's PC build is Windows-only (windows.h outside `_WIN32` guards in path_config_store.h, the profilers,
   mnk_controls, renderdoc, overlay_ui, render_thread, pipeline): no PC verify run on this host yet.
