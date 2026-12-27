# Runs inside the build container: puts the program and its libraries into one AppImage.
# usage: package.sh PROGRAM LAUNCHER MODEL INNOEXTRACT_FOLDER OUTPUT
set -e
D=$(mktemp -d)
U="$D/app/usr"
mkdir -p "$U/bin" "$U/lib" "$U/share/licenses" "$U/share/throne"
cp "$1" "$U/bin/throne"
# every library of ours that the program needs, under the name it asks for
for l in $(ldd "$1" | awk '$3 ~ "^/opt/tod/" {print $3}'); do cp -L "$l" "$U/lib/"; done
strip "$U"/lib/*
for l in "$U"/lib/*; do patchelf --set-rpath '$ORIGIN' "$l"; done
patchelf --set-rpath '$ORIGIN/../lib' "$U/bin/throne"
cp "$4/bin/amd64/innoextract" "$U/bin/"
cp LICENSE "$U/share/licenses/Throne-of-Darkness-Recomp-LICENSE.txt"
cp /opt/tod/licenses/* "$U/share/licenses/"
for f in "$4"/LICENSE* "$4"/license/*; do
  if [ -f "$f" ]; then cp "$f" "$U/share/licenses/innoextract-$(basename "$f")"; fi
done
cp linux/throne.desktop build/linux/throne.png "$D/app/"
ln -s throne.png "$D/app/.DirIcon"
cp "$2" "$D/app/AppRun"
cp recomplauncher.json "$D/app/"
cp "$3" "$U/share/throne/model.bin"
cp linux/Roboto-LICENSE.txt "$U/share/licenses/"
cp assets/model/*-LICENSE.txt "$U/share/licenses/"
sh tools/achlic.sh "$U/share/licenses"
cp assets/header.jpg /opt/launcher/Roboto-Medium.ttf "$U/share/throne/"
mksquashfs "$D/app" "$D/fs" -root-owned -noappend -comp zstd -quiet -no-progress
cat /opt/runtime-x86_64 "$D/fs" > "$5"
chmod +x "$5"
