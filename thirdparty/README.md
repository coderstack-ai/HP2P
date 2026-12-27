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

##

#
