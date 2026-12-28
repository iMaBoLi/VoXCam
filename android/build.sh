#!/bin/sh
# Builds VoXCam.apk without Gradle. Needs a JDK 17 and these Android SDK parts:
#   BUILD_TOOLS=<sdk>/build-tools/34.0.0  ANDROID_JAR=<sdk>/platforms/android-34/android.jar
# Set KEYSTORE to keep one signing key, so new versions install over old ones.
set -e
cd "$(dirname "$0")"
: "${BUILD_TOOLS:?}" "${ANDROID_JAR:?}"
KEYSTORE=${KEYSTORE:-$HOME/.voxcam-debug.keystore}
[ -f "$KEYSTORE" ] || keytool -genkeypair -keystore "$KEYSTORE" -storepass android \
    -keypass android -alias voxcam -keyalg RSA -validity 10000 -dname CN=VoXCam
rm -rf build && mkdir -p build/gen build/classes build/dex
M=app/src/main
# Gradle takes the package name from build.gradle; plain aapt2 needs it in the manifest.
sed 's/<manifest /<manifest package="io.github.imaboli.voxcam" /' $M/AndroidManifest.xml > build/AndroidManifest.xml
"$BUILD_TOOLS/aapt2" compile --dir $M/res -o build/res.zip
"$BUILD_TOOLS/aapt2" link -I "$ANDROID_JAR" --manifest build/AndroidManifest.xml \
    --min-sdk-version 23 --target-sdk-version 34 --version-code 4 --version-name 1.0.3 \
    --java build/gen -o build/unsigned.apk build/res.zip
javac -Xlint:-options -source 8 -target 8 -encoding UTF-8 -classpath "$ANDROID_JAR" \
    -d build/classes build/gen/io/github/imaboli/voxcam/R.java $M/java/io/github/imaboli/voxcam/*.java
"$BUILD_TOOLS/d8" --release --min-api 23 --lib "$ANDROID_JAR" --output build/dex \
    $(find build/classes -name '*.class')
(cd build/dex && zip -q ../unsigned.apk classes.dex)
"$BUILD_TOOLS/zipalign" -f 4 build/unsigned.apk build/aligned.apk
"$BUILD_TOOLS/apksigner" sign --ks "$KEYSTORE" --ks-pass pass:android --out build/VoXCam.apk build/aligned.apk
"$BUILD_TOOLS/apksigner" verify build/VoXCam.apk
echo "built android/build/VoXCam.apk"
