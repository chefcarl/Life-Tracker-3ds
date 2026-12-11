# LifeTracker 3DS

A Magic: The Gathering life counter for the (New) Nintendo 3DS, modeled on the Lotus app.
Written in C with libctru + citro2d.

## Features
- 2–4 players, starting life 20 / 25 / 30 / 40
- Tap the top half of a player's panel for +1, the bottom half for −1. Hold to keep counting.
- Lotus-style running change bubble (+3 / −7) that clears after 2 seconds
- Poison counters (out at 10) and commander damage per opponent (out at 21; also removes life)
- Dice: coin, D4, D6, D8, D10, D12, D20, D100, plus a high roll to decide who goes first
- Game timer, undo (64 steps), and autosave: power off mid-game and you pick up where you left off

## Controls
| Input | Action |
|---|---|
| Touch top / bottom half | +1 / −1 (hold to repeat) |
| D-pad Up / Down | ±1 to selected player |
| D-pad Right / Left | ±5 to selected player |
| L / R | Select previous / next player |
| Y | Tap mode: Life → Poison → Commander damage |
| B | Undo |
| X | Roll current die |
| SELECT | Change die |
| ZL | High roll (who goes first) |
| START | Menu: new game, players, starting life, exit |

**Commander damage:** press Y until the mode says COMMANDER DMG, use L/R to pick the player
whose commander is attacking, then tap the player taking the damage.

## Building
1. Install devkitPro (https://devkitpro.org/wiki/Getting_Started) with the `3ds-dev` group.
   That gives you devkitARM, libctru, citro2d, and the 3DS tools.
2. In this folder run `make`. This builds `LifeTracker3DS.3dsx` for the Homebrew Launcher.

## Easiest: let GitHub build it
1. Create a **public** repository on GitHub. FBI can't download from private repos.
2. Upload everything in this folder, including the hidden `.github` folder, to the `main` branch.
3. Open the **Actions** tab and wait for "Build CIA" to turn green (about 2 minutes).
4. Open **Releases**. The newest release has the QR code. On the 3DS, go to
   **FBI → Remote Install → Scan QR Code** and scan it.

The QR code always points to
`https://github.com/<you>/<repo>/releases/latest/download/LifeTracker3DS.cia`, so the same code
keeps working. Every push makes a new build, and scanning again installs the update.

## Installing with FBI by QR code from your PC (CIA)
FBI's QR install needs a `.cia` file, which you build like this:
1. Put `makerom` and `bannertool` on your PATH (download prebuilt binaries from their GitHub releases:
   3DSGuy/Project_CTR for makerom, and a bannertool build such as diasurgical/bannertool).
2. Run `pip install "qrcode[pil]"`.
3. Run `make qr`. It builds `LifeTracker3DS.cia`, serves it from your PC, and prints a QR code.
   It also saves the code as `fbi_qr.png`.
4. On the 3DS: **FBI → Remote Install → Scan QR Code**, then scan the code.
   The PC and the 3DS must be on the same Wi-Fi. Press Ctrl+C on the PC when the install is done.

If your firewall blocks the download, allow Python on private networks or try another port:
`python3 tools/serve_qr.py LifeTracker3DS.cia 8000`

## Tests (on a PC)
```
gcc -Isource source/game.c tests/test_game.c -o test && ./test
```
