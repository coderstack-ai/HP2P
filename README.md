# windows编译

# Linux编译

## windows安装QT6

```
py -m pip install -U aqtinstall

py -m aqt install-qt -O "D:/Qt" windows desktop 6.8.0 win64_msvc2022_64

py -m aqt install-qt -O "D:/Qt" --base https://mirrors.tuna.tsinghua.edu.cn/qt windows desktop 6.8.0 win64_msvc2022_64
```

## Ubuntu 安装Qt6

```
sudo apt install -y pipx
pipx install aqtinstall
pipx ensurepath


aqt install-qt linux desktop 6.8.0 linux_gcc_64 --outputdir "$HOME/Qt"
```

## Linux 编译

先按 `thirdparty/README.md` 把 Boost、Protobuf 和 OpenSSL 4.1.1 安装到各自的 `prefix`。

```
cmake -S . -B build
cmake --build build --parallel $(nproc)
```

## 安卓签名生成

```
 & "D:\Program Files\Android\Android Studio\jbr\bin\keytool.exe" -genkeypair -v -keystore D:\Projects\HP2P\client-app-chat\android\hp2pchat.keystore -alias hp2pchat -keyalg RSA -keysize 2048 -validity 10000
```
