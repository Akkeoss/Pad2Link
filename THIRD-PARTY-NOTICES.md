# Third-party notices

## SDL (Simple DirectMedia Layer)

Parts of `src/protocol/src/calibration.cpp` (stick calibration parsing and mapping) and
`src/protocol/src/rumble.cpp` (HD rumble encoding) are ported from
`src/joystick/hidapi/SDL_hidapi_switch2.c`. These are altered versions (rewritten in C++)
and are not the original software.

```
Simple DirectMedia Layer
Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

The SDL Switch 2 driver code was contributed by Valve Corporation under the zlib license.

## Ubuntu font

The letters of the emblem on the controller drawing (`assets/controller/s2pro_front.svg`: "2",
"PRO", "CONTROLLER") are outlines of the Ubuntu font (Bold and Medium), licensed under the
[Ubuntu Font Licence 1.0](https://ubuntu.com/legal/font-licence).

## Protocol research

Protocol constants (GATT UUIDs, command IDs, report layouts, flash addresses) come from public
reverse-engineering notes, credited in [docs/REFERENCES.md](docs/REFERENCES.md).
