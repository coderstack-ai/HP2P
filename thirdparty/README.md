# boost

```
git clone https://github.com/boostorg/boost.git --branch boost-1.93.0 --depth 1
cd boost
git submodule update --init --depth 1
```

## windows 编译

```
cmake -S . -B build-mingw -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/gcc.exe" `
  -DCMAKE_CXX_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/g++.exe" `
  -DCMAKE_INSTALL_PREFIX="D:/Projects/HP2P/thirdparty/boost/prefix-mingw" `
  -DBUILD_SHARED_LIBS=OFF `
  -DBUILD_TESTING=OFF `
  -DCMAKE_CXX_STANDARD=17

cmake --build build-mingw --parallel 16
cmake --install build-mingw
```

## Linux编译

```
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DCMAKE_INSTALL_PREFIX=./prefix \
  -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTING=OFF

cmake --build build --parallel $(nproc)
cmake --install build
```

# protobuf

```
git clone https://github.com/protocolbuffers/protobuf.git --branch v37.0 --depth 1

cd protobuf
```

## windows 编译

```
cmake -S . -B build-mingw -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/gcc.exe" `
  -DCMAKE_CXX_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/g++.exe" `
  -DCMAKE_INSTALL_PREFIX="D:/Projects/HP2P/thirdparty/protobuf/prefix-mingw"  `
  -DBUILD_SHARED_LIBS=OFF `
  -DBUILD_TESTING=OFF `
  -DCMAKE_CXX_STANDARD=17 `
  -Dprotobuf_BUILD_SHARED_LIBS=OFF `
  -Dprotobuf_BUILD_TESTS=OFF `
  -Dprotobuf_BUILD_EXAMPLES=OFF `
  -Dprotobuf_BUILD_PROTOC_BINARIES=ON `
  -Dprotobuf_WITH_ZLIB=OFF

cmake --build build-mingw --parallel 16
cmake --install build-mingw
```

## Linux编译

```
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DCMAKE_INSTALL_PREFIX=./prefix \
  -DBUILD_SHARED_LIBS=OFF \
  -Dprotobuf_BUILD_SHARED_LIBS=OFF \
  -Dprotobuf_BUILD_TESTS=OFF \
  -Dprotobuf_BUILD_EXAMPLES=OFF \
  -Dprotobuf_BUILD_PROTOC_BINARIES=ON \
  -Dprotobuf_WITH_ZLIB=OFF

cmake --build build --parallel $(nproc)
cmake --install build

```

# OpenSSL

```
git clone https://github.com/openssl/openssl.git --branch openssl-4.1.1 --depth 1

cd openssl
git submodule update --init --depth 1
```

## Windows 编译

```
# 要安装msys2，安装perl

perl Configure mingw64 --prefix=D:/Projects/HP2P/thirdparty/openssl/prefix-mingw --openssldir=D:/Projects/HP2P/thirdparty/openssl/prefix-mingw/ssl

mingw32-make -j16
mingw32-make install_sw
```

## Linux 编译

在 `thirdparty/openssl` 目录执行：

```
perl ./Configure --prefix="$(pwd)/prefix" --openssldir="$(pwd)/prefix/ssl"

make -j$(nproc)
make install_sw
```

## Android arm64 编译

主机上需要已经装好 MinGW 版 `protoc`，路径是 `thirdparty/protobuf/prefix-mingw/bin/protoc.exe`。
NDK 使用 `C:/Users/Administrator/AppData/Local/Android/Sdk/ndk/30.0.16248370`。

### Boost

```
cmake -S thirdparty/boost -B thirdparty/boost/build-android-arm64 -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_MAKE_PROGRAM="D:/ProgramData/Qt/Tools/Ninja/ninja.exe" `
  -DCMAKE_TOOLCHAIN_FILE="C:/Users/Administrator/AppData/Local/Android/Sdk/ndk/30.0.16248370/build/cmake/android.toolchain.cmake" `
  -DANDROID_ABI=arm64-v8a `
  -DANDROID_PLATFORM=android-28 `
  -DANDROID_STL=c++_shared `
  -DCMAKE_INSTALL_PREFIX="D:/Projects/HP2P/thirdparty/boost/prefix-android-arm64" `
  -DBUILD_SHARED_LIBS=OFF `
  -DBUILD_TESTING=OFF `
  -DCMAKE_CXX_STANDARD=17 `
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON `
  -DBOOST_INCLUDE_LIBRARIES=beast

cmake --build thirdparty/boost/build-android-arm64 --parallel 16
cmake --install thirdparty/boost/build-android-arm64
```

### Protobuf

```
cmake -S thirdparty/protobuf -B thirdparty/protobuf/build-android-arm64 -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_MAKE_PROGRAM="D:/ProgramData/Qt/Tools/Ninja/ninja.exe" `
  -DCMAKE_TOOLCHAIN_FILE="C:/Users/Administrator/AppData/Local/Android/Sdk/ndk/30.0.16248370/build/cmake/android.toolchain.cmake" `
  -DANDROID_ABI=arm64-v8a `
  -DANDROID_PLATFORM=android-28 `
  -DANDROID_STL=c++_shared `
  -DCMAKE_INSTALL_PREFIX="D:/Projects/HP2P/thirdparty/protobuf/prefix-android-arm64" `
  -DBUILD_SHARED_LIBS=OFF `
  -Dprotobuf_BUILD_SHARED_LIBS=OFF `
  -Dprotobuf_BUILD_TESTS=OFF `
  -Dprotobuf_BUILD_EXAMPLES=OFF `
  -Dprotobuf_BUILD_PROTOC_BINARIES=OFF `
  -Dprotobuf_WITH_ZLIB=OFF `
  -DCMAKE_CXX_STANDARD=17 `
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON `
  -DWITH_PROTOC="D:/Projects/HP2P/thirdparty/protobuf/prefix-mingw/bin/protoc.exe" `
  -DFETCHCONTENT_SOURCE_DIR_ABSL="D:/Projects/HP2P/thirdparty/protobuf/build-mingw/_deps/absl-src"

cmake --build thirdparty/protobuf/build-android-arm64 --parallel 16
cmake --install thirdparty/protobuf/build-android-arm64
```

### OpenSSL

在 MSYS2 里执行。先把 NDK 的 clang 放到 PATH 前面。Windows 上这套源码的目录外配置会失败，所以安卓要在源码目录内 Configure。装完后如果还要重编 MinGW 版，再重新执行上面的 mingw64 Configure。

```
export ANDROID_NDK_ROOT=/c/Users/Administrator/AppData/Local/Android/Sdk/ndk/30.0.16248370
export PATH=$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/windows-x86_64/bin:$PATH
cd /d/Projects/HP2P/thirdparty/openssl
perl Configure android-arm64 -D__ANDROID_API__=28 no-shared no-tests --prefix=/d/Projects/HP2P/thirdparty/openssl/prefix-android-arm64 --openssldir=/d/Projects/HP2P/thirdparty/openssl/prefix-android-arm64/ssl
make -j16 build_libs
make install_sw
```
