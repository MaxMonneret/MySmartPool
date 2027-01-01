#!/bin/sh
# Met en ligne la page d'installation, l'APK, la démo web et le PDF (branche gh-pages)
set -e
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -rf "$T" "$T.i"' EXIT
cp site/* "$T/"; cp MySmartPool-3.0.apk "$T/MySmartPool.apk"; cp docs/Dossier_MySmartPool.pdf "$T/"; cp -r app/assets "$T/app"; touch "$T/.nojekyll"
export GIT_INDEX_FILE="$T.i"; git --work-tree="$T" add -A -f .; arbre=$(git write-tree); unset GIT_INDEX_FILE
P=""; git fetch -q origin gh-pages 2>/dev/null && P="-p FETCH_HEAD"
git push origin "$(git commit-tree "$arbre" $P -m 'Mise en ligne'):refs/heads/gh-pages"
