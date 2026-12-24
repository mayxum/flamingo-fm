#!/bin/sh
# Builds Flamingo FM into out/. Needs MinGW-w64 (g++-mingw-w64-x86-64), curl and unzip.
#   tools/build.sh         the plugin and the player
#   tools/build.sh zip     also the download: out/FlamingoFM.zip and its SHA-256
set -e
cd "$(dirname "$0")/.."
mkdir -p inc out/sdk
version=1.0.4402.50
sum=ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b
if [ ! -f inc/WebView2.h ] || [ ! -f out/sdk/WebView2Loader.dll ]; then
    curl -sSfL -o out/sdk/webview2.zip "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$version/microsoft.web.webview2.$version.nupkg"
    echo "$sum  out/sdk/webview2.zip" | sha256sum -c - >/dev/null
    unzip -qoj out/sdk/webview2.zip build/native/include/WebView2.h -d inc
    unzip -qoj out/sdk/webview2.zip build/native/x64/WebView2Loader.dll -d out/sdk
fi
printf '#include <eventtoken.h>\n' >inc/EventToken.h # the header asks for it in capitals
flags="-std=c++17 -O2 -Wall -Wextra -Wno-unknown-pragmas -Wno-cast-function-type -static -s"
x86_64-w64-mingw32-g++ $flags -shared -o out/FlamingoFM.asi src/plugin.cpp -ld2d1 -ldwrite -lgdi32 -lole32 -luuid -luser32
x86_64-w64-mingw32-g++ $flags -Iinc -municode -mwindows -o out/flamingo-player.exe src/player.cpp -lole32 -lshell32 -lgdi32 -luuid -luser32
[ "$1" = zip ] || exit 0
rm -rf out/zip out/FlamingoFM.zip
mkdir -p out/zip/FlamingoFM/web out/zip/FlamingoFM/licenses
cp out/FlamingoFM.asi FlamingoFM.ini out/zip/
cp out/flamingo-player.exe LICENSE README.md out/zip/FlamingoFM/
cp out/sdk/WebView2Loader.dll out/zip/FlamingoFM/WebView2Loader.bin # so named, it is not loaded as a mod
cp web/*.js out/zip/FlamingoFM/web/
cp licenses/* out/zip/FlamingoFM/licenses/
(cd out/zip && zip -qrX ../FlamingoFM.zip .)
(cd out && sha256sum FlamingoFM.zip | tee SHA256SUMS.txt)
