# HP2P 编译

先按 `thirdparty/README.md` 编译对应平台的 Boost、Protobuf 和 OpenSSL。

## Linux 编译(Ubuntu 24.04)

Qt 默认安装在 `$HOME/Qt/6.12.1/gcc_64`。

```
mkdir build-x86-linux64
cd build-x86-linux64

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.1/gcc_64" \
  -DCMAKE_INSTALL_PREFIX="$(pwd)/install"

cmake --build . --parallel $(nproc)
cmake --install .
```

产物在 `build-x86-linux64/install/`。

## Android 编译(Ubuntu 24.04)

需要先完成 Linux 编译第三方库，交叉编译要用主机上的 `protoc`。Qt、Android SDK 和 NDK 使用 Qt 安装的默认路径。

```
export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
export ANDROID_SDK_ROOT=$HOME/Android/Sdk
export ANDROID_NDK_ROOT=$HOME/Android/Sdk/ndk/30.0.16248370

mkdir build-arm64-android
cd build-arm64-android

# 设置java代理
export JAVA_OPTS="-DsocksProxyHost=127.0.0.1 -DsocksProxyPort=10808"

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$HOME/Qt/6.12.1/android_arm64_v8a/lib/cmake/Qt6/qt.toolchain.cmake" \
  -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.1/android_arm64_v8a" \
  -DQT_HOST_PATH="$HOME/Qt/6.12.1/gcc_64" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-28 \
  -DANDROID_STL=c++_shared \
  -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" \
  -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
  -DCMAKE_INSTALL_PREFIX="$(pwd)/install"

cmake --build . --parallel $(nproc)
cmake --install .
```

产物在 `build-arm64-android/install/`。

## Windows 编译(Windows 64)

```
mkdir build-x86-win64
cd build-x86-win64

cmake .. -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_MAKE_PROGRAM="D:/ProgramData/Qt/Tools/Ninja/ninja.exe" `
  -DCMAKE_PREFIX_PATH="D:/ProgramData/Qt/6.12.1/mingw_64" `
  -DCMAKE_C_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/gcc.exe" `
  -DCMAKE_CXX_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/g++.exe" `
  -DCMAKE_INSTALL_PREFIX="./install"

cmake --build . --parallel 16
cmake --install .
```

产物在 `build-x86-win64/install/`。
