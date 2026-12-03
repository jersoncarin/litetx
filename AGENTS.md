# LiteTX — notes for agents

## Layout
- `src/core/` portable core, grouped by job: `system/` (boot, power, storage, defaults, validation), `input/` (sticks, buttons, switches, trims), `mixer/` (mixer, logic + special functions), `ui/` (buzzer + LEDs, alarms), `rf/` (RF, CRSF, ELRS, finder, passthrough), `msp/`. Shared headers are in `include/` (API `litetx_core.h`, HAL `litetx_hal.h`, internals `ltx_internal.h`, types / config / state / MSP ids); core `.c` files include `"../include/ltx_internal.h"`, targets `"../../core/include/litetx_core.h"`; `msp/ltx_msp_internal.h` stays with the MSP files. Keep related code in one file; add a new file only for a clearly separate job. Object files are flat, so `.c` names must be unique across folders.
- `src/targets/t8l_n32g435/` RadioMaster T8L target (NationsTech N32G435, SDK V1.2.1) — tested and flown on real hardware (internal 2.4 GHz ELRS).
- `tests/` host test suites + headless mock HAL (`test_hal.c` / `test_hal.h`) + `run.sh` / `run.ps1`.
- `webui/` React/Vite/TS configurator (MSPv2 over WebSerial, WebHID firmware flasher).
- `docs/` VitePress end-user documentation (`cd docs && npm run dev` / `npm run build`).
- `tools/` holds the ARM toolchain (`xpack-arm-none-eabi-gcc-*`), `format.py`, and `requirements.txt` (pinned clang-format). Prettier is in `webui/package.json`. Keep no root `package.json`.
- `Makefile` targets (`mingw32-make` on Windows, `make` in WSL): `t8l`, `test`, `webui`, `format`, `format-check`, `clean`.

## Workflow
- Run tests with `wsl bash tests/run.sh` (or `.\tests\run.ps1`). Do not hand-build test binaries. Only open `build/tests/<name>.log` when a test fails. Run a subset with `tests/run.sh core msp`; list with `tests/run.sh -l`.
- New tests: add `tests/test_<name>.c` printing `RESULT: <pass> pass, <fail> fail` and exiting non-zero on failure, then add it to `TESTS` in `tests/run.sh`.
- Host tests run core + `tests/test_hal.c`; the `arm` test compiles and links the real N32G435 target.
- After any change in `src/core` or `src/targets/t8l_n32g435`, rebuild the radio firmware with `mingw32-make -j8 t8l`.
- Formatting: `python tools/format.py` (check with `--check`, use `python` on Windows). C uses `.clang-format` (4-space, K&R, 120 cols); WebUI uses `webui/.prettierrc.json` (single quotes, 2 spaces).
- C macro rule (enforced by `tools/format.py`): every `#define` / `#undef` goes at the top of the file, after includes and before the first function (inline functions included).
- Comments (C and WebUI): few, short, plain, and formal. Explain why, hardware facts, frame layouts, units/ranges, or tricky edge cases. Mention EdgeTX only where an implementation directly follows EdgeTX (e.g. `expou()`). No banners (`/* ---- */`), no ALL-CAPS headings, no numbered sections, no issue tags, no obvious comments.
- WebUI changes: avoid `void` expression calls (e.g. `void fn()`); call functions directly or use block-body handlers. Run `npx tsc -b` and `npx vite build` in `webui/`, then stop. Do not start the dev server or open a browser preview.
- Version bumps: when asked to update the version, update `src/core/include/ltx_types.h` (`LTX_VERSION_STR`, `LTX_VERSION_MAJOR`, `LTX_VERSION_MINOR`, `LTX_VERSION_PATCH`), `webui/package.json`, and `docs/package.json`, then rebuild the firmware (`mingw32-make -j8 t8l`).
- Release notes: always include this upgrading section in release descriptions:
  ```markdown
  ### Upgrading
  Flash `litetx_t8l.bin` using the built-in Firmware Flasher at https://litetx.jrsn.one/configurator/. Please backup your configuration via export and once flashing done import it.
  ```
- Documentation: whenever a user-facing feature, setting, button action, or WebUI tab is added or changed, update the relevant guides in `docs/` (plain pilot-friendly English, no hex addresses or developer jargon) and verify with `cd docs && npm run build`.
- Commit names: after any fix, feature, or code change, include a short conventional commit message at the end of the reply.
