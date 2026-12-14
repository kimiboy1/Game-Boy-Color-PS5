# Game Boy Color PS5

**Alpha** homebrew frontend + soft Game Boy / Game Boy Color core for jailbroken PlayStation 5 (SWRR / LuaC0re).

Created by **kimi**.

---

## What this is

- On-console **main menu** (DualSense navigation, sound-ready shell)
- **HTTP upload** from phone or PC (`http://PS5_IP:1337`) — games and saves
- Soft **Game Boy Color** interpreter (CPU, PPU, MBC1/2/3/5, timers, basic APU)
- In-game **pause menu**: aspect, resolution, button bind, **SAVE GAME** (cartridge SRAM), exit
- Version stays **0.1.0** while in alpha test

This is **not** a full commercial-grade emulator. Accuracy and speed are alpha-level. Some titles run; sound is simplified; saves depend on the game writing cartridge RAM.

---

## Requirements

- Jailbroken PS5 with a working **SWRR / LuaC0re** payload path (same class of tooling used by other soft menus on the console)
- Network: PS5 and phone/PC on the **same Wi‑Fi**
- ROMs you **own** (`.gb` / `.gbc`)

We do **not** distribute commercial ROMs or BIOS dumps.

---

## Quick start

1. Send / load `gbc_menu.lua` with your usual LuaC0re launcher (or `menu_launcher.py` if you use that workflow).
2. On the TV, open **SETTINGS** (or Triangle) so the HTTP server is active.
3. On the phone/PC browser: `http://<PS5-IP>:1337`
4. Upload a **Game** (`.gbc` / `.gb` / `.zip`).
5. On PS5: **GAME LIBRARY** → select title → play.
6. **OPTIONS** on DualSense opens the pause menu.

### Folders on console

| Path | Purpose |
|------|---------|
| `/av_contents/content_tmp/games/` | ROM files |
| `/av_contents/content_tmp/saves/` | `.sav` cartridge saves |

---

## Controls

| Input | Menu | In game |
|-------|------|---------|
| D-Pad / Stick | Navigate | Game Boy D-Pad |
| Cross | Confirm | A (default, remappable) |
| Circle | Back | B (default) |
| Options | Settings / Pause | Pause menu |
| R3 | Rescan library | — |

Pause menu: **ASPECT**, **GAME RES** (720p / 1080p / 1440p / Auto), **BIND A**, **SAVE GAME**, **EXIT GAME**, **RESUME**.

---

## Alpha status

| Area | Status |
|------|--------|
| Menu + HTTP | Working |
| Launch `.gbc` / `.gb` | Working for tested titles |
| Graphics | Soft PPU; many games show picture |
| Sound | Soft square channels; rough |
| SAVE GAME | Writes current cartridge SRAM to `.sav` |
| FPS | Often ~45–60 depending on title and settings |
| Accuracy | Incomplete vs Mednafen / Gambatte |

---

## Repository layout

```
gbc_menu.lua          # ready payload for LuaC0re
menu_launcher.py      # optional helper
src/                  # soft core + menu sources (reference)
README.md
LICENSE
```

---

## Suggested GitHub names

- **Repository:** `Game-Boy-Color-PS5` or `game-boy-color-ps5`
- **Release title:** `Game Boy Color PS5 v0.1.0 Alpha`
- **Tag:** `v0.1.0-alpha`

Avoid short forms in public titles when possible: prefer **Game Boy Color PS5** over “GBC PS5”.

---

## Credits

- **kimi** — project / menu / soft core integration
- Built on the PS5 homebrew / LuaC0re ecosystem and community tooling

---

## Legal

- For use only with software and dumps you have the right to use.
- No ROMs, no commercial BIOS files are included in this repository.
- Homebrew on modified consoles may violate platform terms of service; you accept that risk.

---

## License

See [LICENSE](LICENSE) (MIT).
