# Credits and licenses

## VIModLoader by flashierpeak

GoodLoader is a fork of [VIModLoader beta 0.34](https://github.com/flashierpeak/VIModLoader/tree/fbcca2b8a3139480bf55bd9958407a8651ca60a1) by [flashierpeak](https://github.com/flashierpeak). The original loader and the GoodLoader changes are licensed under the [GNU GPL v3](LICENSE).

SEC adapted the loader for Leonida Menu on 28–29 December 2026. Changes include controller input and updates to ViceHook and VISE compatibility.

This source edition is based on GoodLoader in Leonida Menu v0.8. Private host integration is omitted. The two game profiles store function mappings as plain text in `pc_rows.tsv`. The original packer in [tools/pcmap.py](tools/pcmap.py) converts them to the same data used by the loader.

## Other contributions

The following projects retain their own licenses. External dependencies are listed in [dependencies.sh](dependencies.sh). Please keep this file and [LICENSE](LICENSE) with any copies you distribute, including compiled versions.

| What | Where | License |
|---|---|---|
| [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), John Törnblom | linked into the `.elf`, with the change in `tools/sdk-start.patch` | GPL-3.0-or-later |
| [ViceHook](https://github.com/0x000NULL/vicehook), Ethan Aldrich, including its interface, paint table, font and texture readers, and research on scripts, phone and radio | downloaded by `dependencies.sh` and compiled in. Reimplementations in `host/core/phone.cpp`, `phonebook.cpp`, `radio.cpp`, `scripts.cpp` and `port/pe/vicehook_self.cpp` | MIT, below |
| [bcpack-rs](https://github.com/Ahmet-Dedeler/bcpack-rs), Ahmet Dedeler, and in it tables of [silicon-rans](https://github.com/microsoft/silicon-rans), Copyright (c) Microsoft Corporation | in ViceHook's `src/ttpf.cpp`, compiled in | MIT, same text as below |
| [Kerosene](https://github.com/ACDevkit/Kerosene), Copyright (c) 2026 ACDevkit and the Kerosene contributors. The item, animal and prop image table is by afkarxyz | `port/dll/game_names.cpp` (numbers only) | MIT, same text as below |
| [VISE](https://github.com/letilav0/vise), letilav0, including the public plugin headers, C core headers and names and limits for weapon and time cycle variables | downloaded by `dependencies.sh` and compiled in. See `port/pe/weapon_fields.*` and `port/pe/vise_*.cpp` | MIT, below |
| GTA VI NativeDB from ScriptHook VI. Native names and IDs were adapted into tables with PS5 addresses | `game/*/host_all_natives.h`, `host_pc_natives.h`, `vise_natives.h`, `natives_gen.h` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [stb_image, stb_truetype](https://github.com/nothings/stb), Sean Barrett | downloaded by `dependencies.sh`, compiled in | MIT or public domain |
| [minimp3](https://github.com/lieff/minimp3), lieff | `host/core/minimp3` | [CC0 1.0](host/core/minimp3/LICENSE) |
| [Selawik](https://github.com/microsoft/Selawik), Microsoft | `game/common/host_font.h` (drawn from it) and downloaded by `dependencies.sh` | [SIL OFL 1.1](https://openfontlicense.org/open-font-license-official-text/) |

Additional references include [gta-vi-data-dumps](https://github.com/DurtyFree/gta-vi-data-dumps) by DurtyFree for vehicle and pedestrian model names, and [OpenLeonidaMenu](https://github.com/jamesst20/OpenLeonidaMenu) by jamesst20 (MIT) for the data entry method on firmware 14.42. No code was copied from either project.

GTA VI and its marks belong to Rockstar Games / Take-Two Interactive. PlayStation and PS5 belong to Sony Interactive Entertainment. This project is not affiliated with any of them.

## ViceHook

```
MIT License

Copyright (c) 2026 Ethan Aldrich

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## VISE

```
MIT License

Copyright (c) 2026 letilav0

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
