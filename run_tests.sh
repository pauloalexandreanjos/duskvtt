#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
build_dir="${project_dir}/build/vcpkg"

cd "$project_dir"
cmake --preset vcpkg -DBUILD_TESTING=ON
cmake --build --preset vcpkg --target duskvtt_tests

exec "$build_dir/duskvtt_tests" "$@"
