#!/usr/bin/env bash
# 在 MSYS2 UCRT64 环境中生成可整体拷走的 Windows 目录。
# windeployqt 只保证 Qt 自身的部署；FFmpeg 及其递归 DLL 依赖由下面的 imports 闭包补齐。
set -euo pipefail

root_dir=${1:-$(pwd)}
build_dir=${2:-build}
dist_dir=${3:-dist}

cd "$root_dir"
rm -rf "$dist_dir"
mkdir -p "$dist_dir"
cp "$build_dir/soundbutton.exe" "$dist_dir/soundbutton.exe"
windeployqt --release --no-compiler-runtime "$dist_dir/soundbutton.exe"
cp -a sounds "$dist_dir/sounds"
cp README.md "$dist_dir/README.md"

declare -A seen=()
pass=0
while :; do
    pass=$((pass + 1))
    added=0
    # 每轮都重新扫描：新复制的 DLL 还可能继续引入下一层依赖；插件也一起扫描。
    while IFS= read -r -d '' binary; do
        while IFS= read -r dll; do
            [[ -n "$dll" ]] || continue
            key=${dll,,}
            [[ -z "${seen[$key]+x}" ]] || continue
            seen[$key]=1
            src="/ucrt64/bin/$dll"
            if [[ ! -f "$src" ]]; then
                # 某些 import 的名字大小写与实际文件不同，MSYS2 所在环境默认大小写敏感。
                src=$(find /ucrt64/bin -maxdepth 1 -type f -iname "$dll" -print -quit)
            fi
            # 找不到的通常是 Windows 系统 DLL，不能也不应从 MSYS2 复制。
            [[ -n "$src" && -f "$src" ]] || continue
            cp "$src" "$dist_dir/$(basename "$src")"
            added=$((added + 1))
        done < <(objdump -p "$binary" | awk '/DLL Name:/ {print $3}')
    done < <(find "$dist_dir" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)
    echo "依赖扫描第 $pass 轮：新增 $added 个 DLL"
    [[ "$added" -gt 0 ]] || break
done

# 生成机器可核对的文件清单，缺 DLL 的冒烟测试由 CI 在未加入 UCRT64 PATH 的 PowerShell 中执行。
(
    cd "$dist_dir"
    find . -type f -printf '%P\n' | LC_ALL=C sort > MANIFEST.txt
)
echo "Windows 便携目录完成：$root_dir/$dist_dir（$(find "$dist_dir" -type f | wc -l) 个文件）"
