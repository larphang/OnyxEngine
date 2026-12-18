# Onyx Framework

## Choosing Lua

Lua 5.5 is used by default. Configure with `-DLUAJIT=TRUE` to build against
LuaJIT instead:

```sh
cmake -S . -B build -DLUAJIT=TRUE
cmake --build build --config Release
```
