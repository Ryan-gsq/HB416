#!/bin/sh
set -eu
cd "$(dirname "$0")"
w=$(mktemp -d)
trap 'rm -rf "$w"' EXIT
sdk=${ANDROID_HOME:-$HOME/Library/Android/sdk}
bt="$sdk/build-tools/36.0.0"
jar="$sdk/platforms/android-36.1/android.jar"
flags="-Wall -Wextra -Werror"
python3 ui/catalog.py
cc $flags -fsanitize=address,undefined test.c -o "$w/test" -lm
"$w/test"
linux_headers=$(zig env | sed -n 's/.*lib_dir = "\([^"]*\)".*/\1/p')
cc $flags -fsanitize=address,undefined -isystem "$linux_headers/libc/include/any-linux-any" key_test.c -o "$w/key_test"
"$w/key_test"
mkdir -p "$w/lib/arm64-v8a" "$w/classes" ui/res/drawable-nodpi
native="$w/lib/arm64-v8a/libhb416.so"
compile(){ zig cc -D_GNU_SOURCE -target aarch64-linux-musl -O2 -UNDEBUG -static $flags "$1" -o "$2" -s -lm; }
compile bridge.c "$native"
rsvg-convert -w 432 -h 432 ui/mark.svg >ui/res/drawable-nodpi/mark.png
"$bt/aapt2" compile --dir ui/res -o "$w/res.zip"
"$bt/aapt2" link -o "$w/app.apk" --manifest ui/AndroidManifest.xml -I "$jar" "$w/res.zip"
javac -source 11 -target 11 -Xlint:-options -classpath "$jar" -d "$w/stubs" stubs/android/view/*.java
javac -source 11 -target 11 -Xlint:-options -classpath "$jar:$w/stubs" -d "$w/classes" ui/*.java
"$bt/d8" --min-api 29 --lib "$jar" --classpath "$w/stubs" --output "$w" "$w"/classes/local/hb416/settings/*.class
(cd "$w" && zip -q app.apk classes.dex lib/arm64-v8a/libhb416.so)
"$bt/zipalign" -f 4 "$w/app.apk" "$w/aligned.apk"
key="$HOME/.android/hb416-local.jks"
if [ ! -f "$key" ]; then
   (umask 077; keytool -genkeypair -keystore "$key" -alias hb416 -storepass android -keypass android -keyalg RSA -validity 10000 -dname CN=HB416)
fi
"$bt/apksigner" sign --ks "$key" --ks-pass pass:android --out "$w/HB416.apk" "$w/aligned.apk"
"$bt/apksigner" verify "$w/HB416.apk"
mv "$w/HB416.apk" .
if [ "${1:-}" = "--device-test" ]; then
    remote=$(adb shell 'mktemp -d /data/local/tmp/hb416-test.XXXXXX')
    trap 'adb shell "rm -f $remote/test $remote/keys.jar; rmdir $remote" || true; rm -rf "$w"' EXIT
    javac -source 11 -target 11 -Xlint:-options -classpath "$jar:$w/classes" -d "$w/classes" tests/KeyEventTest.java
    pkg="$w/classes/local/hb416/settings"
    "$bt/d8" --min-api 29 --lib "$jar" --classpath "$w/stubs" --output "$w/keys.jar" "$pkg/Pointer.class" "$pkg/Router.class" "$pkg/KeyEventTest.class"
    adb push "$w/keys.jar" "$remote/keys.jar"
    adb shell "CLASSPATH='$remote/keys.jar' app_process /system/bin local.hb416.settings.KeyEventTest"
    for source in replay.c key_test.c; do
        compile "$source" "$w/replay"
        adb push "$w/replay" "$remote/test"
        adb shell "chmod 755 '$remote/test' && '$remote/test'"
    done
    adb push "$native" "$remote/test"
    adb shell "chmod 755 '$remote/test' && '$remote/test' --inspect"
fi
