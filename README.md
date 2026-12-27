# Omaproof

A scratchpad for Lean proofs, for [Omarchy](https://omarchy.org). Write Lean 4 on one side and see the goals at the cursor, and Lean's messages, on the other. There is no project to set up: it opens on one scratch file, which saves itself.

![Omaproof showing a proof and its two goals](docs/screenshot.png)

## Install

On Omarchy, or Arch Linux with a recent Qt:

```sh
git clone https://github.com/yamz8/omaproof.git
cd omaproof/package
makepkg -si
```

This builds the latest release, runs its tests, and installs it as a package, so Omaproof appears in the app launcher. To update, run `git pull` and `makepkg -si` there again; `sudo pacman -R omaproof` removes it.

## Lean

Omaproof needs Lean 4, and shows how to install it when it's missing:

```sh
curl https://elan.lean-lang.org/elan-init.sh -sSf | sh
```

It looks for `lean` on the `PATH`, then in `~/.elan/bin`, then among mise's shims. `OMAPROOF_LEAN=/path/to/lean` picks another.

The scratch file is `~/.local/share/omaproof/Scratch.lean`. Text that can't be saved there, because another program changed the file, waits beside it in `Scratch.lean.unsaved` until you have picked a version. To use a library such as Mathlib, make that folder a Lake project that depends on it (a `lakefile.toml` or `lakefile.lean`), and Omaproof runs `lake serve` there instead. Mathlib is a download of several gigabytes, so Omaproof never fetches it for you.

## Symbols

Type a backslash and a name: `\forall` becomes ∀, `\to` becomes →, `\and` becomes ∧. A name turns into its symbol once nothing longer could follow, or at the next character that isn't part of it. The names are those of Lean's VS Code extension. Some of the symbols, such as ℕ, mean something only with Mathlib; plain Lean calls that one `Nat`.

## Names

As you type a name Lean knows, those that continue it appear below, with the type of the chosen one. Tab takes it. Return still ends the line, unless you went to a name with the arrows. The list stays away where you are making up a name of your own; Ctrl+Space brings it anywhere. With Mathlib, Lean needs a while to gather its names the first time, minutes on a small computer; the goals don't wait for it.

Rest the mouse on a name or a tactic, or press Ctrl+I at the cursor, to see what it is.

## Shortcuts

| Key | Action |
| --- | --- |
| Tab | Finish a symbol, take the suggested name, or indent |
| Shift+Tab | Outdent |
| Ctrl+Space | Suggest names |
| Up / Down | Pick among suggested names; Tab or Return takes it, Escape closes the list |
| Ctrl+I | Show what is at the cursor: its type and documentation |
| Ctrl+. | Use what Lean suggests on this line ("Try this") |
| Ctrl+F | Find; symbols can be written by name there too |
| F3 / Shift+F3 | Next / previous match |
| Page Up / Page Down | Move a screenful |
| F8 / Shift+F8 | Next / previous message |
| Alt+Up / Alt+Down | Scroll the goals, or what Ctrl+I shows |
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
