# mod/: Commandos Enhanced Controls proxy `winmm.dll`

| Path | Content |
|---|---|
| `src/` | DLL sources (forwarding layer generated from `winmm_exports.txt` by `gen_proxy.py`) |
| `tests/test_native.c` | Native unit tests (SHA-256, action-list cycle, wheel planning, detent normalisation, pending resolution) and a pass-accurate simulation of the wheel pipeline against the game's input rules |
| `tests/test_forward.c` | Windows test exe: forwarding + unsupported-exe guard (run under Wine) |
| `tests/ingame_wheel_test.py`, `tests/ingame_session.py` | Automated in-game tests (game under Wine) |
| `tools/cec_sendkey.c`, `tools/cec_snap.c` | Test helpers: post input to the game window; capture the Wine desktop |
| `build.sh`, `run_tests.sh`, `deploy_test.sh`, `wine_tool.sh` | Build, test, install/remove (game/working only), run helpers in the game's Wine desktop |

Documentation: `docs/stage2_proxy_dll.md` (loader, forwarding, build/deploy), `docs/stage3_wheel_cycling.md` (action cycle), `docs/stage2_testing.md`, `docs/stage3_testing.md`.

Generated binaries go to `builds/` (git-ignored). Nothing here contains game code or data.
