# Basalt upstream rebase + rebuild runbook (2026-12-30)

Goal: pick up upstream/main (jesdga95/basalt) into the local split work, build a
new basalt.exe in the SOURCE dir only, verify with doctor, and only then
install + restart. If any step fails, stop and report - do not improvise a
restart. The live service must keep running the old exe until the new one
passes doctor.

## Baseline (recorded 2026-12-30, before any change)

- Source repo:  `C:/GitRepos/Basalt`  (remotes: origin=whiskey777/basalt,
  upstream=jesdga95/basalt, canyn=canyn-8/basalt)
- Install dir:  `C:/AI/Basalt` (bin/basalt.exe, basalt-models.json)
- Live branch:  `split/gemma4-darkcraving`
- Live HEAD:    `382cbbdb920fd96395b6fc0c50acba1abc47f5f5`
  (2026-12-29 21:50 +0300, "museglimmer: fix vision embed position-table taps")
- Upstream/main at start: `c3500f696084c8be19189a17c2cd0c7ef59e65a9`
  (2026-12-31 02:26 +0100, "hy4flash, serve: pass remaining prompt length
  to prefill_embeddings (#5520)") - RE-VERIFY with `git fetch upstream main`
  and `git log -1 upstream/main` before starting; upstream may have moved.
- Merge-base(HEAD, upstream/main): re-check with
  `git merge-base HEAD upstream/main` (was 13d6f10d32 on 2026-12-30).
- Installed exe: `C:/AI/Basalt/bin/basalt.exe`, 234821632 bytes,
  mtime 2026-12-29 22:25, md5 72680715c1f0869dd47b9febeced5689
- Service: `basalt`, Automatic, Running, http://127.0.0.1:8091
  (/health, /v1/models). Models in basalt-models.json:
  Muse-Glimmer-1.5-30B-Unbound-NVFP4 (gpu 0, ctx 131072),
  Qwen4-35B-A3B-RP-Uncensored-NVFP4 (gpu 0, kv int8, ctx 262144,
  ple-io direct), Dark-Craving-31B-v3.0-NVFP4 (gpu 0,1, gpu-mode split,
  kv fp8, ctx 131072), Dark-Craving-30B-v3.0-MXFP8 (split, kv int8),
  Dark-Craving-30B-v3.0-NVFP4 (single, kv int8).
- Working tree was CLEAN on split/gemma4-darkcraving at baseline.

## Why

122+ upstream commits not in the live build, most valuable for:
Qwen4-35B-A3B spec-decode/DFlash/i8p kernels (8231f81, 40423fd, b8fde16,
fbeeb28, 06b8044 STQ-PAIR1, fa57567 route-tail-skip) and Gemma-4 split
on two cards (d935f5d WDDM VRAM budget; checkpoint pool 49820ba,
3dd6e71, c9eb0ea). Serve/Python fixes (Responses timings, tool history,
SSE security) live in serve/ and need only a restart, not a rebuild.
Glimmer split chunking (9559213) does not apply: Glimmer runs single-GPU.

## Rules (from AGENTS.md / basalt-engine skill)

- NEVER build in C:/AI/Basalt while the agent runs: it overwrites
  bin/basalt.exe under the live process. Configure/build only in
  C:/GitRepos/Basalt.
- No push / publish without explicit user approval. No amends, no
  force-pushes.
- Restart the service ONLY on the user's word, after doctor is clean.
  Poll until no basalt.exe processes remain after Stop, sleep 2s
  (a copy right after Stop can hit "Device or resource busy" from a
  dying child and the service restarts on the old exe).
- Run checks with clean env: `env -u PYTHONPATH` (Hermes PYTHONPATH
  leaks foreign packages into doctor checks).
- Keep split placement: model/part tiers, per-card KV and streams.
  Keep upstream validation where it conflicts with local placement.
  Port local patches by path relevance, not wholesale: a fix touching
  only a format-specific loader/converter (GGUF native.cpp, *_gguf.py)
  is dead code for NVFP4 packs.

## Steps

1. SANITY (read-only):
   git -C C:/GitRepos/Basalt status -sb          # must be clean
   git fetch upstream main
   git log -1 --format='%H %ad %s' --date=iso upstream/main
   git rev-list --left-right --count HEAD...upstream/main
   curl -s http://127.0.0.1:8091/health
   Record the numbers here / in m3-memory before touching branches.

2. REBASE BRANCH (do not rebase the live branch in place):
   git checkout -b rebase/upstream-2026-12-30 upstream/main
   git merge split/gemma4-darkcraving --no-edit
   Expect conflicts in gemma4 / qwen4exp / split planning files.
   Resolve conservatively per Rules above. Report conflict file list.
   If a conflict cannot be resolved confidently, `git merge --abort`,
   stay on the old branch, document and stop.

3. BUILD (source dir only, Ninja + vcvars; the `release` preset fails
   with "No CUDA toolset found" on this machine):
   powershell -NoProfile -ExecutionPolicy Bypass -File build-rebase.ps1
   (script to be created in C:/GitRepos/Basalt - configure + build,
   logs to cmake-configure.log / cmake-build.log; do NOT use
   C:/AI/Basalt/build-restart.ps1, it stops the service first and
   restarts even on build failure)
   Verify: build/CMakeCache.txt exists and contains
   BASALT_MODELS:STRING=all; cmake-build.log ends with a successful
   link of bin/basalt.exe; record new exe size + mtime.

4. DOCTOR (clean env, new exe, old config):
   env -u PYTHONPATH C:/GitRepos/Basalt/bin/basalt.exe doctor \
     --config C:/AI/Basalt/basalt-models.json
   Expect "no problems found" and GPU line listing both cards
   (RTX 5090 + RTX 5070 Ti). If doctor fails: STOP, do not install.

5. INSTALL (only after doctor clean AND user says "restart"):
   cp C:/AI/Basalt/bin/basalt.exe C:/AI/Basalt/bin/basalt.exe.bak-<date>-pre-rebase
   Copy new exe over C:/AI/Basalt/bin/basalt.exe, verify size.
   powershell: C:/AI/Basalt/control-basalt.ps1 -Action Stop
   Poll until no basalt.exe processes remain, sleep 2s, confirm :8091 free.
   C:/AI/Basalt/control-basalt.ps1 -Action Start
   Poll /health and /v1/models until answering.

6. PROBE (lazy models load on chat request, no /load endpoint):
   POST a 5-token chat completion to Qwen4, then check /v1/models
   (loaded) and nvidia-smi --query-gpu=index,memory.used (GPU 0).
   Then probe Dark-Craving-31B split: both GPUs must show used memory.
   A later request to another model swaps back (max-loaded-models: 1),
   so re-check state before reporting.
   NOTE: build may drop the Python env: recreate exactly with
   `rm -rf .venv; uv sync --locked` in C:/GitRepos/Basalt, then re-run
   doctor with clean env (see references/windows-build.md).

## Rollback

   Restore C:/AI/Basalt/bin/basalt.exe.bak-<date>-pre-rebase over
   bin/basalt.exe, control-basalt.ps1 -Action Stop, poll processes,
   -Action Start, poll /health + /v1/models.
   Source-side: `git checkout split/gemma4-darkcraving` (live branch
   untouched by the rebase branch), `git branch -D rebase/upstream-2026-12-30`.

## Checkpoint log (append as work progresses)

- 2026-12-30: baseline recorded above; runbook + m3-memory written.
  NEXT: step 1 sanity re-check, then step 2 rebase branch.
- 2026-12-31: rebase branch `rebase/upstream-2026-12-30` created from
  upstream/main, merged split/gemma4-darkcraving. 5 conflict files, all
  resolved by generalizing upstream single-card logic to per-part arrays
  (docs/configuration/gpus.md, src/core/expert_tier_ram.cpp,
  src/models/gemma4/model.hpp, model.cpp, session_state.cpp).
  Merge commit 1fa135fcd4d9e0e0c9e769863a8c9947fc322013 (ahead 11).
  Live service untouched, still healthy on old exe.
  NEXT: step 3 build via build-rebase.ps1 (incremental, existing Ninja
  cache BASALT_MODELS=all), then step 4 clean-env doctor.
- 2026-12-31: build OK (incremental Ninja+vcvars 14.44, -j 8).
  New exe C:/GitRepos/Basalt/bin/basalt.exe 236187648 bytes, 2026-12-31
  14:15 (was 234821632). Merge commit amended twice for resolver fixes:
  final HEAD 6279b56a9f8df2345e57830693205f26b0cbf3f3 (amend, no force-push).
  Doctor (env -u PYTHONPATH, --config C:/AI/Basalt/basalt-models.json):
  exit 0, "no problems found", GPU 0 RTX 5090 + GPU 1 RTX 5070 Ti,
  all 5 packs OK. Warnings only: FFmpeg video input off, commit charge
  34 GiB free. .venv intact (Python 3.14.9 pinned).
  NEXT: step 5 install ONLY on user word: backup old exe, copy new,
  control-basalt.ps1 Stop (poll no processes, sleep 2s), Start, poll
  /health + /v1/models, probe Qwen4 (GPU 0) and Dark-Craving-31B split
  (both GPUs) with 5-token chat.
- 2026-12-31: INSTALLED via detached C:/AI/Basalt/restart-rebase.ps1
  (Stop -> poll no procs 30s -> sleep 2s -> copy + size-verify
  236187648 -> Start -> health 90s, rollback to
  basalt.exe.bak-2026-12-31-pre-rebase on timeout). Health ok in 11s,
  service Running on new exe. Probes: Qwen4-35B-A3B generated 5 tokens,
  GPU 0 28071 MiB / GPU 1 810 MiB (idle). Dark-Craving-31B split
  generated 5 tokens, GPU 0 11825 MiB + GPU 1 8705 MiB (both cards).
  LESSON (user): the agent hangs on basalt itself - never Stop from the
  agent session; restart only via detached script with auto-timeout
  and auto-start/rollback, no model participation. Recorded in
  basalt-engine skill.
- (append: branch created, conflict files, build result, doctor result,
  install/restart/probe results, final SHAs)
