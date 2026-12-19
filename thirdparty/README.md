# boost

```
git clone https://github.com/boostorg/boost.git --branch boost-1.93.0 --depth 1
```

## 拉取子模块

```
cd boost
git submodule update --init --depth 1
```

## windows 编译

```
cmake -S . -B build `
  -G "Visual Studio 17 2022" `
  -A x64 `
  "-DCMAKE_INSTALL_PREFIX=./prefix" `
  "-DBUILD_SHARED_LIBS=OFF" `
  "-DBUILD_TESTING=OFF" `
  "-DBOOST_RUNTIME_LINK=shared"

cmake --build build --config Release --parallel
cmake --install build --config Release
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
cmake -S . -B build `
    -G "Visual Studio 17 2022" `
    -A x64 `
    "-DCMAKE_INSTALL_PREFIX=./prefix" `
    "-DCMAKE_CXX_STANDARD=17" `
    "-DBUILD_SHARED_LIBS=OFF" `
    "-Dprotobuf_BUILD_SHARED_LIBS=OFF" `
    "-Dprotobuf_BUILD_TESTS=OFF" `
    "-Dprotobuf_BUILD_EXAMPLES=OFF" `
    "-Dprotobuf_BUILD_PROTOC_BINARIES=ON" `
    "-Dprotobuf_MSVC_STATIC_RUNTIME=OFF" `
    "-Dprotobuf_WITH_ZLIB=OFF"

cmake --build build --config Release --parallel
cmake --install build --config Release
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

# sqlite

```
git clone https://github.com/sqlite/sqlite.git --branch version-3.55.0 --depth 1
```

## windows 编译

```
nmake /f Makefile.msc libsqlite3.lib USE_CRT_DLL=1
if not exist prefix\include mkdir prefix\include
if not exist prefix\lib mkdir prefix\lib
copy /Y sqlite3.h prefix\include\
copy /Y libsqlite3.lib prefix\lib\
```

## Linux编译

```
mkdir -p build
cd build
../configure --prefix="$(pwd)/../prefix" --disable-shared --disable-tcl CFLAGS="-O2 -fPIC"
make -j"$(nproc)"
make install
```
