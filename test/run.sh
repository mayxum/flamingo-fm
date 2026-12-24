#!/bin/sh
# Builds the stand-ins and runs the plugin against them under Wine, five parts
# at once, each with its own screen and Wine folder.
here=$(cd "$(dirname "$0")" && pwd); out=${1:-/tmp/ytmtest}
f="-std=c++17 -O2 -Wall -Wno-cast-function-type -Wno-unused-function -Wno-misleading-indentation -static -s"
mkdir -p "$out/bin/FlamingoFM" && cd "$out/bin" || exit 1
x86_64-w64-mingw32-g++ -w $f -shared -o ViceHook.dll "$here/fakehook.cpp" -luser32 &
x86_64-w64-mingw32-g++ -w $f -shared -o hid.dll "$here/fakehid.cpp" &
x86_64-w64-mingw32-g++ $f -municode -o FlamingoFM/flamingo-player.exe "$here/fakeplayer.cpp" &
x86_64-w64-mingw32-g++ $f -o host.exe "$here/host.cpp" -luser32 &
wait
cp "$here/../out/FlamingoFM.asi" .
n=20
for part in first pad radio larp keys; do
    n=$((n + 1))
    (
        rm -rf "$out/$part" && cp -r "$out/bin" "$out/$part" && cd "$out/$part" || exit 1
        [ -d "$out/wine-$part" ] || cp -r "${WINEPREFIX:-/tmp/wp}" "$out/wine-$part"
        Xvfb :$n -screen 0 1920x1080x24 >/dev/null 2>&1 & x=$!
        sleep 1
        env -i HOME="$HOME" PATH=/usr/bin:/bin DISPLAY=:$n WINEPREFIX="$out/wine-$part" WINEDLLOVERRIDES=hid=n WINEDEBUG=-all LANG=C.UTF-8 timeout 100 wine host.exe $part >log.txt 2>&1
        kill $x
    ) &
done
wait
command -v node >/dev/null && { echo "== page"; for t in youtube apple spotify; do echo "-- $t"; node "$here/$t.js"; done; }
for part in first pad radio larp keys; do echo "== $part"; cat "$out/$part/log.txt"; done
