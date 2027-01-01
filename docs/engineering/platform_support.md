# 平台支持

## 支持矩阵

| 平台 | 架构 | 编译器 | 状态 | CI job |
|---|---|---|---|---|
| macOS | arm64 | AppleClang 16+（Xcode 16+） | 支持（CI 通过） | `Build & Test (macOS arm64 AppleClang)` |
| Linux | x86_64 | GCC 14 | 支持（CI 通过） | `Build & Test (Linux x86_64 GCC 14)` |
| Linux | arm64 | GCC 14 | 支持（CI 通过；另用 manylinux arm64 Docker 验证过） | `Build & Test (Linux arm64 GCC 14)` |
| Windows | x86_64 | MinGW-w64 GCC 13.2+ | 实验性：CI 待首跑验证 | `Build & Test (Windows x64 MinGW-w64)` |

**编译器政策：** Linux 仅 GCC；macOS 仅 AppleClang；Windows 仅 MinGW-w64 GCC。clang++、clang-cl、`cl.exe`、Cygwin/MSYS 和 32 位构建都会在 CMake 配置阶段被拒绝。Conan 依赖按实际标准库推断 `compiler.libcxx`，不使用 `compiler.runtime`。

**CI 说明：** 4 个 `Build & Test` job 各自完成配置、构建、8 个 ctest 和 `C_SUC_001` 功能测试；2 个 ASan job 覆盖 Linux x86_64/arm64 GCC 14（`ASAN_OPTIONS=detect_leaks=0:abort_on_error=1`，LSan 关闭），macOS 与 Windows 不做 ASan。PR 场景只自动运行 `lint`、两个 Linux `Build & Test` 和两个 ASan；macOS 与 Windows 通过 `workflow_dispatch` 手动触发，可用 `platform` 参数选 `all` / `linux` / `macos` / `windows`。Windows job 在 CI 首跑验证前保持 `continue-on-error`。

**最低版本：** C++20；CMake ≥ 3.24；Conan `>=2.33,<3`；Linux GCC ≥ 13.2；macOS AppleClang ≥ 16；Windows MinGW-w64 GCC ≥ 13.2。以上下限同时是 `CMakeLists.txt` 配置阶段的硬门禁。

## 各平台构建

### macOS

```bash
./RUN.sh --mode debug
ctest --test-dir build/Debug --output-on-failure
```

### Linux（GCC 14）

```bash
sudo apt-get install -y g++-14 ninja-build
cmake -S . -B build/ci -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DYUN_BUILD_TESTS=ON \
  -DYUN_BUILD_PYTHON=OFF \
  -DCMAKE_C_COMPILER=gcc-14 \
  -DCMAKE_CXX_COMPILER=g++-14 \
  -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES="$PWD/cmake/conan.cmake"
cmake --build build/ci --parallel
ctest --test-dir build/ci --output-on-failure
```

### Windows（MinGW-w64 GCC）

前置条件：MSYS2 UCRT64 环境的 GCC 13.2+（`pacman -S mingw-w64-ucrt-x86_64-gcc`）、CMake、Ninja、Conan 2.33+。在 UCRT64 shell 中执行：

```bash
cmake -S . -B build/mingw -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DYUN_BUILD_TESTS=ON -DYUN_BUILD_PYTHON=OFF \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
  -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES="$PWD/cmake/conan.cmake"
cmake --build build/mingw --parallel
ctest --test-dir build/mingw --output-on-failure
```

首次构建依赖时 Conan 多会从源码编译（`--build=missing`），耗时较长。

## 功能测试

```bash
python scripts/ci/run_functional_case.py \
  --build-dir build/ci \
  --case-zip .ci/yun-cases/feature_tests/C_SUC_001.zip \
  --work-dir build/functional
```

脚本会在任意平台自动查找 `vrp_exec` / `vrp_exec.exe`，解压用例并校验 4 个输出 JSON。

CI 的每个 `Build & Test` job 都会执行该用例，工作目录为 `$RUNNER_TEMP/yun-case`；失败时会把 `LastTest.log` 和用例输出目录下的 `*.log` 上传为 artifact（保留 7 天）。脚本用 `pathlib` 解析路径，在 Windows 上自动选择 `vrp_exec.exe`，所以在 `shell: bash` 的 step 里调用也能正常工作。

## 本地验证 Linux arm64（Docker Desktop）

Apple Silicon + Docker Desktop 可以原生运行 `linux/arm64` 容器：

```bash
docker run --rm --platform linux/arm64 \
  -v "$PWD:/src:ro" \
  -v "/path/to/C_SUC_001.zip:/case.zip:ro" \
  quay.io/pypa/manylinux_2_28_aarch64:latest bash -lc '
    source /opt/rh/gcc-toolset-14/enable
    cp -a /src /tmp/src
    /opt/python/cp311-cp311/bin/python -m pip install -q "conan>=2.33,<3"
    export PATH="$(dirname /opt/python/cp311-cp311/bin/python):$PATH"
    export CONAN_HOME=/tmp/conan
    conan profile detect --force
    cmake -S /tmp/src -B /tmp/build -G "Unix Makefiles" \
      -DCMAKE_BUILD_TYPE=Debug -DYUN_BUILD_TESTS=ON -DYUN_BUILD_PYTHON=OFF \
      -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
      -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=/tmp/src/cmake/conan.cmake \
      "-DCONAN_INSTALL_ARGS=--build=missing;--lockfile=/tmp/src/conan.lock"
    cmake --build /tmp/build --parallel 2
    ctest --test-dir /tmp/build --output-on-failure --timeout 300
    /opt/python/cp311-cp311/bin/python /tmp/src/scripts/ci/run_functional_case.py \
      --build-dir /tmp/build --case-zip /case.zip --work-dir /tmp/yun-case
  '
```

说明：

- Conan 会写源码根目录的 `CMakeUserPresets.json`，所以容器里先 `cp -a /src /tmp/src`，不要只读挂载后直接构建。
- Docker Desktop VM 内存有限；`--parallel 2` 可避免 `cc1plus` 被 OOM kill。
- 该镜像用于构建/验证 Linux arm64 SDK 的 manylinux_2_28 基线。
- Docker Desktop 不能运行 Windows 容器；Windows ARM64 已不在支持矩阵内。

## 已知限制

- 不支持 MSVC 编译器（`cl.exe`）、clang-cl 与 clang++；Windows 仅支持 MinGW-w64 GCC。
- 不支持 Cygwin/MSYS 与 32 位 Windows。
- macOS 与 Windows 暂不支持 ASan；CI 的 ASan 只覆盖 Linux x86_64/arm64。
- Windows job 在 CI 首跑验证前保持 `continue-on-error`。
- 预编译 SDK 覆盖 macOS arm64、Linux x86_64/arm64、Windows x86_64 四个平台：macOS 产物由 `macos-26` runner（Xcode 26，macOS 26 SDK）构建，最低 Xcode 26，旧 SDK 的 libc++ 在 `std::atomic::wait` 的 backoff 区间调用 `sched_yield`，会让 SDK 消费方变慢约 15%；Linux 以 manylinux_2_28（glibc ≥ 2.28，GCC 14）为基线；Windows 产物改用 MinGW-w64 GCC 构建，需配合 MinGW-w64 工具链消费。SDK 的端到端消费验证由 `yunpyopt` 负责，详见 [sdk_guide.md](../guides/sdk_guide.md)。
- Python 扩展（`YUN_BUILD_PYTHON=ON`）在 Windows 上需用 MinGW-w64 工具链构建；CPython 官方 Windows 发行版用 MSVC 编译，签名的 ABI 不保证兼容，发布扩展前需在目标 Python 上验证导入。
