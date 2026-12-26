# Where the Android tools are. Another computer: set ANDROID_SDK_ROOT and JAVA_HOME before.
SDK=${ANDROID_SDK_ROOT:-$LOCALAPPDATA/Android/Sdk}; SDK=$(cygpath -m "$SDK")
NDK=$SDK/ndk/27.0.12077973; TC=$NDK/toolchains/llvm/prebuilt/windows-x86_64; BT=$SDK/build-tools/35.0.0; PLATFORM=$SDK/platforms/android-34/android.jar
export JAVA_HOME=${JAVA_HOME:-C:/Program Files/Android/Android Studio/jbr}
CMAKE=$SDK/cmake/3.31.5/bin/cmake.exe; NINJA=$SDK/cmake/3.31.5/bin/ninja.exe; API=29
ROOT=$(cygpath -m "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)")
# QABI=x86_64: for tests in the emulator, in a folder of its own
QABI=${QABI:-arm64-v8a}; if [ $QABI = x86_64 ]; then QB=build/quest-x86_64; TRIPLE=x86_64-linux-android; else QB=build/quest; TRIPLE=aarch64-linux-android; fi
QCMAKE=(-DQB=$ROOT/$QB -G Ninja -DCMAKE_MAKE_PROGRAM=$NINJA -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake -DANDROID_ABI=$QABI -DANDROID_PLATFORM=android-$API -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -Wno-deprecated)
