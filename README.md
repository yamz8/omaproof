# Omaproof

A scratchpad for Lean proofs, for [Omarchy](https://omarchy.org). Write Lean 4 on one side and see the goals at the cursor, and Lean's messages, on the other. There is no project to set up: it opens on one scratch file, which saves itself.

![Omaproof showing a proof and its two goals](docs/screenshot.png)

## Lean

Omaproof needs Lean 4, and shows how to install it when it's missing:

```sh
curl https://elan.lean-lang.org/elan-init.sh -sSf | sh
```

It looks for `lean` on the `PATH`, then in `~/.elan/bin`, then among mise's shims. `OMAPROOF_LEAN=/path/to/lean` picks another.

The scratch file is `~/.local/share/omaproof/Scratch.lean`. Text that can't be saved there, because another program changed the file, waits beside it in `Scratch.lean.unsaved` until you have picked a version. To use a library such as Mathlib, make that folder a Lake project that depends on it (a `lakefile.toml` or `lakefile.lean`), and Omaproof runs `lake serve` there instead. Mathlib is a download of several gigabytes, so Omaproof never fetches it for you.

## Symbols

Type a backslash and a name: `\forall` becomes ∀, `\to` becomes →, `\and` becomes ∧. A name turns into its symbol once nothing longer could follow, or at the next character that isn't part of it. The names are those of Lean's VS Code extension. Some of the symbols, such as ℕ, mean something only with Mathlib; plain Lean calls that one `Nat`.

## Shortcuts

| Key | Action |
| --- | --- |
| Tab | Finish a symbol, or indent |
| Shift+Tab | Outdent |
| Ctrl+. | Use what Lean suggests on this line ("Try this") |
| Ctrl+F | Find; symbols can be written by name there too |
| F3 / Shift+F3 | Next / previous match |
| Page Up / Page Down | Move a screenful |
| F8 / Shift+F8 | Next / previous message |
| Alt+Up / Alt+Down | Scroll the goals |
| F6 | Go to the buttons, when there are any |
| Ctrl+/ | Comment or uncomment |
| Ctrl+Z / Ctrl+Shift+Z | Undo / redo |
| Ctrl+R | Start Lean again |
| F1 or Ctrl+? | Show the shortcuts |
| Ctrl+Q or Ctrl+W | Quit |

## Building

```sh
bin/build                                    # into build/
bin/test                                     # builds, then runs the tests; -j3 runs them side by side
cmake --install build --prefix ~/.local      # into the app launcher
```

The tests use a stand-in for Lean. `build/real_lean_check` runs the same client against the Lean you have installed; CI does that on every push. With `OMAPROOF_PROJECT` set to a Lake project that has Mathlib, it checks a proof that uses it too.

## License

MIT. The symbol names in `src/abbreviations.json` come from [vscode-lean4](https://github.com/leanprover/vscode-lean4), under the Apache License 2.0 in `LICENSES/`.
