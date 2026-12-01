# Writing these docs

The docs live in the `docs/` folder of the repository and are built with [Material for MkDocs](https://squidfunk.github.io/mkdocs-material/). Every push to `main` that changes them rebuilds and publishes the site through the **Docs** workflow.

## Generated pages

Two pages are made from the code during the build, so they never go stale:

- **Supported devices**: `tools/gen_supported_devices.py` reads `src/z2s_devices_database.h`.
- **Telnet console**: copied from `telnet.md` in the repository root.

They aren't stored in `docs/` (see `docs/reference/.gitignore`). The same script also refreshes the root `supported-devices.md` when run without arguments.

## Preview on your computer

```
pip install "mkdocs-material>=9.7.5,<10"
python tools/gen_supported_devices.py docs/reference/supported-devices.md
cp telnet.md putty.png docs/reference/
mkdocs serve
```

Then open `http://127.0.0.1:8000`. The page reloads when you save a file.

## Style

The docs are written in English and read by many people through a browser translator, so:

- **Write short sentences**, one idea each. Translators handle them much better.
- **Use one word for one thing.** If a page says "channel", don't switch to "endpoint" or "entity" for the same thing.
- **Write GUI labels exactly as on screen, in code style**, for example `Pairing mode (disable/enable for 180 s)`. Code is marked so translators leave it alone, and readers can find the label on the screen.
- **Say what the reader does and what happens**, rather than how the code works. Developer details go in the Developers section.
- **Mark open questions with an HTML comment** (`<!-- TODO: ... -->`). It doesn't show on the site.
