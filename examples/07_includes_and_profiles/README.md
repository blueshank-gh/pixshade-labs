# 07 Includes and Profiles

Shares one include between two pixel shaders, with custom entry points and a discovery macro.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\07_includes_and_profiles
```

Use `--preset pulse` for the animated pixel shader.

## Try

- Change `PSL_TINT` in `psl.project.json`.
- Edit `shaders/common.hlsli` and see both pixel shaders change.
- Rename an entry point and update the matching discovery rule.

The manifest sets include roots, macros, entry points, and profiles.
