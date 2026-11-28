# LiteTX — *Keep it simple!*

Open-source firmware and browser configurator for the RadioMaster T8L.

- [Read the Documentation](https://litetx.jrsn.one)
- [Open Web Configurator & Flasher](https://litetx.jrsn.one/configurator/)

## Build Manually

Requires `arm-none-eabi-gcc` (ARM GCC toolchain), `make` (`mingw32-make` on Windows), and Node.js (for WebUI / Docs).

### Firmware
```sh
make -j8            # builds build/t8l/litetx_t8l.bin (.hex, .elf)
make clean          # remove build output
```
*(On Windows, use `mingw32-make` instead of `make`.)*

### Web Configurator
```sh
cd webui
npm install
npm run dev         # local dev server
npm run build       # production build -> webui/dist/
```

### Documentation
```sh
cd docs
npm install
npm run dev         # local preview
npm run build       # production build -> docs/.vitepress/dist/
```

### Tests
```sh
make test           # runs tests/run.sh (Linux / WSL)
```

## License

Released under the [GNU General Public License v2.0 (GPL-2.0)](LICENSE).

## Author

**Jerson Carin**

*LiteTX is an independent open-source project and is not affiliated with or endorsed by RadioMaster.*
