#!/usr/bin/env bash
# Cut the b161 "Christmas special" release from this working tree.
#
#   bash tools/release-b161.sh            # commit + annotated tag, locally (nothing leaves this machine)
#   bash tools/release-b161.sh --push     # ...and push master and the tag
#
# Pushing the tag starts .github/workflows/ci.yml:
#   * the Linux + Windows builds, the full test suite and the worldchecks,
#   * the GitHub release "Angels95 Build b161" with the installer, both bundles, every binary and
#     the launcher (Angels95Patcher) assets; its body is releases/b161.md + .github/release-downloads.md,
#     which is also what the launcher shows in its Patch Notes tab,
#   * the "Deploy to VPS" job (environment: production), which rsyncs GameData and the new
#     AngelServ to the live server and restarts it.
set -euo pipefail
cd "$(dirname "$0")/.."
TAG=b161
PUSH=0; [ "${1:-}" = "--push" ] && PUSH=1

[ "$(git branch --show-current)" = "master" ] || { echo "not on master" >&2; exit 1; }
git fetch -q origin
[ "$(git rev-list --count HEAD..origin/master)" = "0" ] || { echo "origin/master has new commits - pull first" >&2; exit 1; }
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null && { echo "tag $TAG already exists" >&2; exit 1; }
[ -f "releases/$TAG.md" ] || { echo "releases/$TAG.md missing" >&2; exit 1; }
for s in AngelPatcher setup; do                              # CI checks the submodules out at the recorded commits
  git -C "$s" branch -r --contains HEAD | grep -q . || { echo "$s HEAD is not on its remote - push it first" >&2; exit 1; }
done

git add -A
# Never ship session scratch or saves (both are git-ignored; this is the belt to that brace).
if git diff --cached --name-only | grep -E '^(_to_delete/|Claude outputs/|GameData/Saves/|System/)' ; then
  echo "scratch files staged - aborting" >&2; git reset -q; exit 1
fi
big=$(git diff --cached --name-only -z | xargs -0 -r du -k 2>/dev/null | awk '$1 > 51200 {print $2}')
[ -z "$big" ] || { echo "files over 50 MB staged (GitHub rejects >100 MB):"; echo "$big"; }
git diff --cached --stat | tail -1

git commit -q -F - <<'EOF'
release: b161 Christmas special

- New launcher: Angels95 Patcher (Win95-style UI, install path, key art) in every bundle
- Northwind Refinery '98 pass (same layout; textured models, signs, icicles, baked lightmap;
  draw calls ~1710 -> ~68; DM time limit on; flux_carbine / selenite_blade / automag)
- Moonlit Hill DM (new walled deathmatch arena); Moonlit_Hill becomes the Moonlit Sanctuary hub
- Silent Pines regional zone, Pandora Grove, '98 look, LOD and baked sun lightmap
- Baked ground lightmaps, new HUD, angel player models, gear L1-L4, NPCs/quests/trade,
  zone ambience, oz_glow / cut-out / shared-texture GLB materials, maxdist / LOD
- Fixes: join spawn sync (client + server), packaged worlds resolve their own models,
  TF.sav restore, heightmap sampling centre
- CI: release body (and launcher patch notes) from releases/<tag>.md

Notes: releases/b161.md
EOF
git tag -a "$TAG" -m "Angels95 $TAG - Christmas special"
echo "committed $(git rev-parse --short HEAD) and tagged $TAG"

if [ "$PUSH" = 1 ]; then
  git push origin master
  git push origin "$TAG"
  echo "pushed - watch https://github.com/TribeWarez/Angels-95/actions"
else
  echo "not pushed. To release:  git push origin master && git push origin $TAG"
  echo "to undo the local commit:  git tag -d $TAG && git reset --soft HEAD~1"
fi
