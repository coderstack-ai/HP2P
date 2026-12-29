# OpenSSL 编译

## 下载

```
git clone https://github.com/openssl/openssl.git --branch openssl-4.1.1 --depth 1
cd openssl
git submodule update --init --depth 1
```

## windows编译(Windows 64)

要安装 perl，并把 MinGW 放到 PATH。OpenSSL 的 `--prefix` 必须是绝对路径。

```
$env:PATH = "D:/ProgramData/Qt/Tools/mingw1510_64/bin;" + $env:PATH

mkdir build-x86-win64
cd build-x86-win64

perl ../Configure mingw64 --prefix="$($PWD.Path.Replace('\','/'))/install" --openssldir="$($PWD.Path.Replace('\','/'))/install/ssl"

mingw32-make -j16
mingw32-make install
```

## android编译(Ubuntu 24.04)

要安装 MSYS2 和 perl。在 MSYS2 里执行。OpenSSL 需要用 `/c/...` 这种路径识别 NDK 里的 clang。

```
C:\ProgramData\msys64\msys2_shell.cmd -msys -here -no-start

export ANDROID_NDK_ROOT=/c/Users/Administrator/AppData/Local/Android/Sdk/ndk/30.0.16248370
export PATH=$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/windows-x86_64/bin:$PATH

mkdir build-arm64-android
cd build-arm64-android

perl ../Configure android-arm64 -D__ANDROID_API__=28 no-shared no-tests --prefix="$(pwd -W)/install" --openssldir="$(pwd -W)/install/ssl"

make -j16 build_libs
make install_sw
```

## Linux编译(Ubuntu 24.04)

```
mkdir build-x86-linux64
cd build-x86-linux64

perl ../Configure linux-x86_64 --prefix="$(pwd)/install" --openssldir="$(pwd)/install/ssl"

make -j$(nproc)
make install
```

## mac编译(MAC)

```
mkdir build-arm64-mac
cd build-arm64-mac

perl ../Configure darwin64-arm64-cc --prefix="$(pwd)/install" --openssldir="$(pwd)/install/ssl"

make -j$(sysctl -n hw.ncpu)
make install
```

## iphone编译(MAC)

在 macOS 上执行，需要已安装 Xcode。

```
mkdir build-arm64-iphone
cd build-arm64-iphone

perl ../Configure ios64-xcrun no-shared no-tests --prefix="$(pwd)/install" --openssldir="$(pwd)/install/ssl" -miphoneos-version-min=13.0

make -j$(sysctl -n hw.ncpu) build_libs
make install
```

# boost 编译

## 下载

```
git clone https://github.com/boostorg/boost.git --branch boost-1.93.0 --depth 1
cd boost
git submodule update --init --depth 1
```

## windows编译(Windows 64)

```
mkdir build-x86-win64
cd build-x86-win64
cmake .. -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/gcc.exe" `
  -DCMAKE_CXX_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/g++.exe" `
  -DCMAKE_INSTALL_PREFIX="./install" `
  -DOPENSSL_ROOT_DIR="D:/Projects/HP2P/thirdparty/openssl/build-x86-win64/install" `
  -DBUILD_SHARED_LIBS=OFF `
  -DBUILD_TESTING=OFF `
  -DCMAKE_CXX_STANDARD=17

cmake --build . --parallel 16
cmake --install .
```

## android编译(Ubuntu 24.04)

```
mkdir build-arm64-android
cd build-arm64-android

cmake .. -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_MAKE_PROGRAM="D:/ProgramData/Qt/Tools/Ninja/ninja.exe" `
  -DCMAKE_TOOLCHAIN_FILE="C:/Users/Administrator/AppData/Local/Android/Sdk/ndk/30.0.16248370/build/cmake/android.toolchain.cmake" `
  -DANDROID_ABI=arm64-v8a `
  -DANDROID_PLATFORM=android-28 `
  -DANDROID_STL=c++_shared `
  -DCMAKE_INSTALL_PREFIX="./install" `
  -DBUILD_SHARED_LIBS=OFF `
  -DBUILD_TESTING=OFF `
  -DCMAKE_CXX_STANDARD=17 `
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON `
  -DBOOST_INCLUDE_LIBRARIES=beast

cmake --build . --parallel 16
cmake --install .
```

## Linux编译(Ubuntu 24.04)

```
mkdir build-x86-linux64
cd build-x86-linux64

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="./install" \
  -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTING=OFF \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DBOOST_INCLUDE_LIBRARIES=beast

cmake --build . --parallel $(nproc)
cmake --install .
```

## mac编译(MAC)

```
mkdir build-arm64-mac
cd build-arm64-mac

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_INSTALL_PREFIX="./install" \
  -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTING=OFF \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DBOOST_INCLUDE_LIBRARIES=beast

cmake --build . --parallel $(sysctl -n hw.ncpu)
cmake --install .
```

## iphone编译(MAC)

在 macOS 上执行，需要已安装 Xcode。

```
mkdir build-arm64-iphone
cd build-arm64-iphone

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
  -DCMAKE_INSTALL_PREFIX="./install" \
  -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTING=OFF \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DBOOST_INCLUDE_LIBRARIES=beast

cmake --build . --parallel $(sysctl -n hw.ncpu)
cmake --install .
```

# protobuf 编译

## 下载

```
git clone https://github.com/protocolbuffers/protobuf.git --branch v37.0 --depth 1
cd protobuf
git submodule update --init --depth 1
```

## windows编译(Windows 64)

```
mkdir build-x86-win64
cd build-x86-win64
cmake .. -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/gcc.exe" `
  -DCMAKE_CXX_COMPILER="D:/ProgramData/Qt/Tools/mingw1510_64/bin/g++.exe" `
  -DCMAKE_INSTALL_PREFIX="./install" `
  -DBUILD_SHARED_LIBS=OFF `
  -DBUILD_TESTING=OFF `
  -DCMAKE_CXX_STANDARD=17 `
  -Dprotobuf_BUILD_SHARED_LIBS=OFF `
  -Dprotobuf_BUILD_TESTS=OFF `
  -Dprotobuf_BUILD_EXAMPLES=OFF `
  -Dprotobuf_BUILD_PROTOC_BINARIES=ON `
  -Dprotobuf_WITH_ZLIB=OFF

cmake --build . --parallel 16
cmake --install .
```

## android编译(Ubuntu 24.04)

先完成 Windows 编译，交叉编译需要主机上的 `protoc`。

```
mkdir build-arm64-android
cd build-arm64-android

cmake .. -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_MAKE_PROGRAM="D:/ProgramData/Qt/Tools/Ninja/ninja.exe" `
  -DCMAKE_TOOLCHAIN_FILE="C:/Users/Administrator/AppData/Local/Android/Sdk/ndk/30.0.16248370/build/cmake/android.toolchain.cmake" `
  -DANDROID_ABI=arm64-v8a `
  -DANDROID_PLATFORM=android-28 `
  -DANDROID_STL=c++_shared `
  -DCMAKE_INSTALL_PREFIX="./install" `
  -DBUILD_SHARED_LIBS=OFF `
  -DBUILD_TESTING=OFF `
  -DCMAKE_CXX_STANDARD=17 `
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON `
  -Dprotobuf_BUILD_SHARED_LIBS=OFF `
  -Dprotobuf_BUILD_TESTS=OFF `
  -Dprotobuf_BUILD_EXAMPLES=OFF `
  -Dprotobuf_BUILD_PROTOC_BINARIES=OFF `
  -Dprotobuf_WITH_ZLIB=OFF `
  -DWITH_PROTOC="../build-x86-win64/install/bin/protoc.exe" `
  -DFETCHCONTENT_SOURCE_DIR_ABSL="../build-x86-win64/_deps/absl-src"

cmake --build . --parallel 16
cmake --install .
```

## Linux编译(Ubuntu 24.04)

```
mkdir build-x86-linux64
cd build-x86-linux64

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="./install" \
  -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTING=OFF \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -Dprotobuf_BUILD_SHARED_LIBS=OFF \
  -Dprotobuf_BUILD_TESTS=OFF \
  -Dprotobuf_BUILD_EXAMPLES=OFF \
  -Dprotobuf_BUILD_PROTOC_BINARIES=ON \
  -Dprotobuf_WITH_ZLIB=OFF

cmake --build . --parallel $(nproc)
cmake --install .
```

## mac编译(MAC)

```
mkdir build-arm64-mac
cd build-arm64-mac

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_INSTALL_PREFIX="./install" \
  -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTING=OFF \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -Dprotobuf_BUILD_SHARED_LIBS=OFF \
  -Dprotobuf_BUILD_TESTS=OFF \
  -Dprotobuf_BUILD_EXAMPLES=OFF \
  -Dprotobuf_BUILD_PROTOC_BINARIES=ON \
  -Dprotobuf_WITH_ZLIB=OFF

cmake --build . --parallel $(sysctl -n hw.ncpu)
cmake --install .
```

## iphone编译(MAC)

在 macOS 上执行，需要已安装 Xcode。先完成 Mac 编译，交叉编译需要主机上的 `protoc`。

```
mkdir build-arm64-iphone
cd build-arm64-iphone

cmake .. \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
  -DCMAKE_INSTALL_PREFIX="./install" \
  -DBUILD_SHARED_LIBS=OFF \
  -DBUILD_TESTING=OFF \
  -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -Dprotobuf_BUILD_SHARED_LIBS=OFF \
  -Dprotobuf_BUILD_TESTS=OFF \
  -Dprotobuf_BUILD_EXAMPLES=OFF \
  -Dprotobuf_BUILD_PROTOC_BINARIES=OFF \
  -Dprotobuf_WITH_ZLIB=OFF \
  -DWITH_PROTOC="../build-arm64-mac/install/bin/protoc" \
  -DFETCHCONTENT_SOURCE_DIR_ABSL="../build-arm64-mac/_deps/absl-src"

cmake --build . --parallel $(sysctl -n hw.ncpu)
cmake --install .
```
