#!/usr/bin/env bash
# gpustress 构建脚本（Linux / WSL）
#
# 和 build.bat 同一套算法：每个架构编一份 cubin，打包成 C++ 数组，宿主程序是
# 纯 C++、不链 CUDA 运行时。运行时按卡的计算能力挑对应那份 cubin，所以一个
# 二进制能覆盖 Toolkit 认识的所有卡；老驱动也不用升级，因为它永远只被要求
# 认自己那张卡对应的代码。
#
# 构建机需要：nvcc、g++、python3。目标机什么都不用装。
set -euo pipefail
cd "$(dirname "$0")"

for t in nvcc g++ python3; do
    if ! command -v "$t" >/dev/null 2>&1; then
        echo "[x] 找不到 $t"
        [ "$t" = "nvcc" ] && echo "    装好 Toolkit 后：export PATH=/usr/local/cuda/bin:\$PATH"
        exit 2
    fi
done

echo "[*] $(nvcc --version | grep -i release)"

# 白名单：这份代码打算跑的架构。nvcc 没列的会被静默跳过，所以一份列表能覆盖
# 所有 Toolkit 版本。
WANT="50 52 60 61 70 75 80 86 89 90 100 101 103 120 121"

ARCHS="$(nvcc --list-gpu-arch 2>/dev/null | tr -d '\r' | sed -n 's/^compute_\([0-9][0-9]*\)$/\1/p' || true)"

HIT=""
TOPAR=""
for a in $WANT; do
    if printf '%s\n' "$ARCHS" | grep -qx "$a"; then
        HIT="$HIT $a"
        TOPAR="$a"
    fi
done

if [ -z "$TOPAR" ]; then
    echo "[x] nvcc 列出的架构全都不在白名单里（或 nvcc 太老，没有 --list-gpu-arch）。"
    echo "    对比一下： nvcc --list-gpu-arch"
    echo "    和 $(basename "$0") 里的 WANT"
    exit 2
fi
echo "[*] 架构:$HIT   （+PTX $TOPAR）"

mkdir -p cubins
rm -f cubins/*.cubin cubins/*.ptx
for a in $HIT; do
    echo "    sm_$a"
    nvcc -cubin -arch=sm_"$a" -Wno-deprecated-gpu-targets -allow-unsupported-compiler -o cubins/sm_"$a".cubin kernels.cu
done

echo "[*] PTX compute_$TOPAR"
nvcc -ptx -arch=compute_"$TOPAR" -Wno-deprecated-gpu-targets -allow-unsupported-compiler -o cubins/compute_"$TOPAR".ptx kernels.cu

python3 gen_header.py

echo "[*] 编译宿主程序..."
g++ -O2 -std=c++17 gpustress.cpp gfx3d.cpp kernels_data.cpp -o gpustress -ldl -lpthread

echo
echo "[ok] 生成 ./gpustress"
echo "    先跑自检：./gpustress --selftest"
echo "    内嵌的 cubin 在 cubins/ 里，每个架构一份"
