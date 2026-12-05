# Chill Void
First-person hangout sandbox. You are Peter (you see his arms) in a neon bedroom with your girlfriend.

## Build
    cmake -B build
    cmake --build build --config Release
(or push to GitHub: the included workflow builds the Windows exe for you.)

## Controls
WASD move (you can stand on the bed), Shift sprint, mouse look
1-5 equip (press 1 again to switch between your 3 carts, 4 again for the 2nd joint), Q holster
Hold LEFT MOUSE = inhale / sip, release = finish.  Unlit joint: LEFT MOUSE lights it with your lighter.
M inspect cart | T smoke-ring trick | E talk / pass things to her / open the stash (restock) | R sober up | F1 help | ESC pause

## Items
- Cart: all carts have the same yellow oil. Each has a hidden quality. Press M to tilt it and watch the oil:
  THICK, slow-moving oil = good (lasts, hits strong).  THIN, fast-moving oil = boof (drains fast, weak).
  The battery LED flashes at the bottom when you inhale and blinks 3x when the cart is dead.
- Whiskey: runs out.   - Nic vape: instant head-rush, LED flash.
- Joint: needs the lighter, burns down by itself and smokes even when you aren't pulling.
- Lighter: runs out slowly (flame + each light).
- Smoke lingers: the room fills with haze (hotbox).

## Tuning (main.cpp)
oil per pull: `Lerp(0.22f, 0.07f, c.q)`   joint burn: `dt / 330.0f`   lighter: `0.018f * dt` and `0.03f`   haze decay: `dt / 150.0f`

## Assets
Generated from your originals by (needs Python + numpy):
    python3 tools/prep_assets.py <originals> assets     whiskey, nic vape, joint, room, girl (split in 4 small files so github.com uploads work)
    python3 tools/prep_fp.py     <originals> assets     Peter's first-person arms + all baked arm poses
