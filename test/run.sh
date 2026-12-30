#!/bin/sh
# Builds the stand-ins and runs the plugin against them under Wine, each part at the
# same time as the others, with its own screen and Wine folder. Fails if anything is wrong.
#   sh tools/build.sh && sh test/run.sh [folder]     needs wine, Xvfb and MinGW-w64
here=$(cd "$(dirname "$0")" && pwd); out=${1:-/tmp/fmtest}
parts="first pad runtime tequila darner radio larp keys robust crash"
f="-std=c++17 -O2 -Wall -Wno-cast-function-type -Wno-unused-function -Wno-misleading-indentation -static -s"
mkdir -p "$out/bin/FlamingoFM" && cd "$out/bin" || exit 1
rm -f ./*.exe ./*.dll ./*.asi FlamingoFM/*.exe
x86_64-w64-mingw32-g++ -w $f -shared -o ViceHook.dll "$here/fakehook.cpp" -luser32 &
x86_64-w64-mingw32-g++ -w $f -shared -o hid.dll "$here/fakehid.cpp" &
x86_64-w64-mingw32-g++ $f -municode -o FlamingoFM/flamingo-player.exe "$here/fakeplayer.cpp" &
x86_64-w64-mingw32-g++ $f -o host.exe "$here/host.cpp" -luser32 &
x86_64-w64-mingw32-g++ -w $f -shared -o larp_runtime.dll "$here/fakeruntime.cpp" &
x86_64-w64-mingw32-g++ $f -DRUNTIME='L"larp_runtime.dll"' -o host-runtime.exe "$here/host.cpp" -luser32 &
x86_64-w64-mingw32-g++ $f -o unit.exe "$here/unit.cpp" &
x86_64-w64-mingw32-g++ $f -DRUNTIME='L"tequila_native.dll"' -o host-tequila.exe "$here/host.cpp" -luser32 &
x86_64-w64-mingw32-g++ $f -DRUNTIME='L"darner_native.dll"' -o host-darner.exe "$here/host.cpp" -luser32 &
wait
cp larp_runtime.dll tequila_native.dll
cp larp_runtime.dll darner_native.dll
cp "$here/../out/FlamingoFM.asi" . || exit 1
prefix=${WINEPREFIX:-$out/wine}
clean() { env -i HOME="$HOME" PATH=/usr/bin:/bin WINEDEBUG=-all LANG=C.UTF-8 "$@"; }
[ -d "$prefix" ] || clean WINEPREFIX="$prefix" xvfb-run -a wineboot -i >/dev/null 2>&1
n=20
for part in $parts; do
    n=$((n + 1))
    (
        rm -rf "$out/$part" && cp -r "$out/bin" "$out/$part" && cd "$out/$part" || exit 1
        [ -d "$out/wine-$part" ] || cp -r "$prefix" "$out/wine-$part"
        Xvfb :$n -screen 0 1920x1080x24 >/dev/null 2>&1 & x=$!
        sleep 1
        exe=host.exe; [ $part = runtime ] && exe=host-runtime.exe; [ $part = tequila ] && exe=host-tequila.exe; [ $part = darner ] && exe=host-darner.exe
        clean DISPLAY=:$n WINEPREFIX="$out/wine-$part" WINEDLLOVERRIDES=hid=n timeout 100 wine $exe $part >log.txt 2>&1
        kill $x
    ) &
done
(cd "$out/bin" && [ -d "$out/wine-unit" ] || cp -r "$prefix" "$out/wine-unit"; cd "$out/bin" && clean WINEPREFIX="$out/wine-unit" timeout 100 wine unit.exe >"$out/unit.txt" 2>&1)
wait
wrong=0
echo "== unit"; cat "$out/unit.txt"; grep -q '^0 wrong' "$out/unit.txt" || wrong=1
for part in $parts; do echo "== $part"; cat "$out/$part/log.txt"; grep -q '^0 wrong' "$out/$part/log.txt" || wrong=1; done
[ $wrong = 0 ] && echo "everything passed" || echo "SOMETHING IS WRONG"
exit $wrong
