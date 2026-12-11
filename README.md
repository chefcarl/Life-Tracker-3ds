# LifeTracker 3DS

A Magic: The Gathering life counter for the (New) Nintendo 3DS, modeled on the Lotus app.
Written in C with libctru + citro2d.

## Features
- 2–4 players. Every square faces its player around the table (the 3DS lies flat in the middle).
  With 2 players the halves turn sideways to face the left and right ends of the console.
- Tap a square's left side for −1, right side for +1, from that player's point of view. Hold to repeat.
- Life loss shakes the number and flashes red; life gain hops it with a gold glow and pastel stars.
- **Commander damage:** swipe your square sideways. Your colour slides away, the others fade to grey
  counters showing the damage you've received from each player (lethal at 21). Partners get two counters.
- **Colours and Partners:** swipe your square "up" (towards the middle) to pick one of 10 colours or turn on Partners.
- **High roll (X):** colour-matched 3D d20s roll across both screens, bounce off walls and each other, tie re-rolls,
  and the winner gets a rainbow, stars, a spotlight and a random win sound.
- Knocked-out players get a random loss message that changes every 10 seconds.
- Top screen: the LifeTracker logo over a spinning d20 and glows in each player's colour that fade as their life drops.
- Undo (B), quick die roll (ZL, Select changes the die), autosave, and a Start menu with players, starting life,
  high roll and sound on/off.

## Sound
The 3DS needs its DSP firmware dumped for homebrew sound: if the app is silent, run "DSP1" once
(it creates `sdmc:/3ds/dspfirm.cdc`). To use your own win sound, put a 16-bit `win.wav` in
`sdmc:/3ds/LifeTracker3DS/`; it replaces the built-in ones.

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
