# Onyx Framework
###### Onyx is currently in development without a stable release. The current version is 0.0.1-Delicious

Onyx is a Lua5.5 framework tailored for creating games.

These docs are currently incomplete and only show the functions without heavy documentation.

---

The onyx file tree is simple. Only one file (main.lua) is required in the base of the game folder tree. Though two files are recommended (main.lua + config.lua)

```filetree
├── game/
│   ├── main.lua
│   └── config.lua
```

## main.lua
---

The main.lua is recommended to be relatively empty. Only using things that should be used globally or for loading things.

```lua
function onyx.create()
end

function onyx.update(dt)
end

function onyx.keypressed(key)
end

function onyx.keyreleased(key)
end

function onyx.draw(dt)

end
```

## config.lua
---

The config.lua file is used for applying game-specific settings that you will use for your game.

In config.lua, you will define the onyx.system.config function that gets called before anything in main.lua

Here, you would load all the modules you will be using inside onyx.loadModules({})

Allowed Entries:

- animation

- audio

- filesystem

- graphics

- input

- math

- state

At the end of the function, you have to return a table of game configs

```lua
function onyx.system.config()
    onyx.loadModules({
        "graphics",
        "input",
        "state",
        "animation",
        "math",
        "audio",
        "filesystem",
    })

    return {
        title = "Onyx Title",
        width = 1280,
        height = 720,
        scaleMode = "letterbox",
        fullscreen = false,
        vsync = true,
        debug = true,
        renderer = "vulkan", -- vulkan, opengl, dx11, dx12
        identity = "OnyxIdentity",
    }
end
```

