#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${repo_root}/build-ubuntu"

required_packages=(
    build-essential
    cmake
    pkg-config
    qtbase5-dev
    libqt5svg5-dev
    libpoppler-qt5-dev
)

missing_packages=()
for package in "${required_packages[@]}"; do
    if ! dpkg-query -W -f='${Status}' "${package}" 2>/dev/null | grep -q "install ok installed"; then
        missing_packages+=("${package}")
    fi
done

if ((${#missing_packages[@]})); then
    printf 'Missing Ubuntu build dependencies:\n'
    printf '  %s\n' "${missing_packages[@]}"
    printf '\nInstall them with:\n'
    printf '  sudo apt-get update\n'
    printf '  sudo apt-get install -y %s\n' "${missing_packages[*]}"
    exit 1
fi

cmake -S "${repo_root}/TikzEdtQt" -B "${build_dir}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${build_dir}" --parallel

printf '\nBuilt: %s/TikzEdtQt\n' "${build_dir}"
