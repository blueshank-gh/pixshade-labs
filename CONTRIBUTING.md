# Contributing

## Build

Use Visual Studio 2022 with the Desktop development with C++ workload, CMake 3.25 or newer, and an x64 toolchain.

From the standalone repository root:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

## Test

Build first, then verify every example:

```powershell
.\build\bin\Release\psl.exe examples\01_hello_sphere --verify
```

The CI workflow runs `--verify` on every example folder that contains a `psl.project.json`, then runs the reload test:

```powershell
.\build\bin\Release\psl.exe examples\01_hello_sphere --reload-test
```

- `--verify` compiles shaders, loads scenarios and graphs, evaluates the scene and materials headlessly, and fails on duplicate logical shader names.\
  It does not need a GPU device.
- `--list` compiles shaders and lists reflected data without a GPU device.\
  It can fail when a shader fails to compile, so treat it as a verification command, not as a directory listing.
- `--capture` needs a real D3D9 device.\
  Do not add capture to CI.

The CI workflow also packages the Release build with CPack and uploads the versioned ZIP.\
The version is written to `build/version.txt` during configure.\
To build the same archive locally:

```powershell
cpack --config build/CPackConfig.cmake -C Release -G ZIP
```

Runtime prerequisites for the packaged binary are listed in the README: Windows 10 or 11 x64, the Visual C++ 2015-2022 Redistributable x64, Direct3D 9 and D3DCompiler 47, and a Shader Model 3 device for preview and capture.

## Format

CI checks formatting with clang-format 20.1.8. Install it with:

```powershell
python -m pip install clang-format==20.1.8
```

Check files with:

```powershell
clang-format --dry-run --Werror --style=file path\to\file.cpp
```

## Release

1. Update the version in `project(psl VERSION ...)` in `CMakeLists.txt`.
2. Commit the version change.
3. Create and push a tag named `vX.Y.Z` that matches the version.
4. The release workflow calls CI, reuses the CI package artifact, verifies the tag, writes the SHA-256 file, and publishes the release.

## Examples

- Keep every example self-contained.
  It should build and verify with the repository checked out at any location.
- Keep shader discovery and scenario paths relative to the example folder.
- Do not reference paths outside the example or the standalone repository.
- Do not commit build output, captures, `.psl` state, or IDE files.
- Use ASCII punctuation in source, documentation, and example text.
- Add a short README or comment only when it helps a new user understand the example.
  The code and manifest should remain readable on their own.
- Keep each example README short: one-sentence purpose, the standalone run command, what to look for, and a few things to try.