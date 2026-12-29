[![GoodLoader · Source only · GoodFeelings](.github/goodloader.svg)](https://goodfeelings.cc/)

**GoodLoader** is the part of **Leonida Menu v0.8** that lets compatible PC mods for GTA VI run on PS5 using their original `.asi` and `.dll` files.

> [!IMPORTANT]
> **Source code only.** There is no ready-to-run PS5 payload (`.elf`) in this repository. No game files or playable mods are included.

## Xbox → PS5 address mapping

GoodLoader maps Xbox function offsets used by PC mods to the corresponding PS5 addresses. Each table covers **134,094** offsets, with **61,987** mappings enabled for [01.002.001](game/01.002.001/pc_rows.tsv) and **47,582** for [01.003.001](game/01.003.001/pc_rows.tsv).

## Thank you, flashierpeak 💙

[**flashierpeak**](https://github.com/flashierpeak) created [**VIModLoader**](https://github.com/flashierpeak/VIModLoader), the foundation of GoodLoader.

From loading a mod to drawing its menu on screen, we use your work every step of the way. Thank you for sharing your code so freely. **GoodLoader wouldn’t exist without you.**

**[Support flashierpeak on Ko-fi ↗](https://ko-fi.com/flashierpeak)**

---

[Loader](payload/) · [Game profiles](game/) · [Host](host/) · [Compatibility](port/) · [Tests](tests/) · [GPL-3.0](LICENSE) · [Credits and licenses](THIRD-PARTY.md)
