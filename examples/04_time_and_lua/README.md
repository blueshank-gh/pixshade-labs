# 04 Time and Lua

Drives a shader from the built-in Time node and a Lua script.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\04_time_and_lua
```

The sphere pulses through several colors.

## Try

- Edit `scripts/spin.lua` and change the returned color.
- Make the pulse faster by multiplying `ctx.time` in the script.
- Wire Lua ports 1 to 4 to different register components in `graphs/material.json`.

The script reloads when you save it.
