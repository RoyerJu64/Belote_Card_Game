#!/usr/bin/env bash
# Régénère les ressources du client à partir des sources de ce dossier.
#   ./build_assets.sh cards   cartes et icônes   (Chromium + ffmpeg)
#   ./build_assets.sh scene   salle, table, éclairage (Blender, ~1 min sur GPU)
#   ./build_assets.sh         les deux
# Les fichiers produits sont versionnés : jouer ou compiler n'exige rien de tout ça.
set -euo pipefail
cd "$(dirname "$0")"
tex=../assets/textures
what=${1:-all}

if [[ $what == cards || $what == all ]]; then
    tmp=$(mktemp -d)
    trap 'rm -r "$tmp"' EXIT
    python3 cards.py "$tmp"
    shot() {
        chromium --headless=new --user-data-dir="$tmp/profile-$1" --hide-scrollbars \
            --force-device-scale-factor=1 --default-background-color=00000000 \
            --allow-file-access-from-files --window-size="$2" \
            --screenshot="$tmp/$1.png" "file://$tmp/$1.html" >/dev/null 2>&1
    }
    shot color 3072,2680 & shot mask 3072,2680 & shot icons 1024,256 & wait
    # alpha = 1 - dorure : le shader sait ainsi où l'encre est métallisée.
    ffmpeg -v error -y -i "$tmp/color.png" -i "$tmp/mask.png" -filter_complex \
        "[1]format=gray,negate[m];[0]format=rgb24[c];[c][m]alphamerge" "$tex/cards.png"
    cp "$tmp/icons.png" "$tex/icons.png"
fi
if [[ $what == scene || $what == all ]]; then
    blender -b -P scene.py
fi
