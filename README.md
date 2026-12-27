# Hbrid p2p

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

```
sudo apt install -y libssl-dev



cmake -S . -B build
cmake --build build --parallel $(nproc)
```
