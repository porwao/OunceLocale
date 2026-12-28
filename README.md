# Ounce Locale Switcher

Change the language and region of single games on a Switch 2 that runs
[kaiHEN](https://github.com/ouncebrew/kaihen), from the console.

This is a fork of [NX Locale Switcher](https://github.com/HamletDuFromage/nx-locale-switcher)
by HamletDuFromage, ported to the Switch 2 (Ounce).

> **Early version.** Tried on one Switch 2 so far, where version 2.0.0 changed the
> locale of Kirby Air Riders. Other games may differ.
> kaiHEN itself is a work in progress that gives homebrew access to the whole
> system.

## Install

1. Copy `ounce-locale-switcher.nro` to `/switch/` on the SD card.
2. Start hbmenu (hold R while you open a game) and open the app.
3. Choose a game, then a language, a region or both.
4. Close the game if it is open, and start it again.

*Reset locale settings* takes a game back to the system's settings, and
*Reset all locales* does so for every game.

It needs kaiHEN's LayeredFS, which is on by default. With `enabled = 0` under
`[layeredfs]` in `/kaihen/config/kaihen.ini`, games ignore the changes.

## How it works

The original writes a setting that Atmosphère reads. kaiHEN has no such setting,
so this port brings its own: a small module that LayeredFS loads with the game.

The app stamps the locale that you choose into a copy of the module and saves it
as one more `subsdk` in the game's folder, `/kaihen/contents/<ID>/exefs/`. When
the game starts, the module points the game's calls to these SDK functions at
its own answers, and then does nothing more:

| Function | Answer |
| --- | --- |
| `nn::oe::GetDesiredLanguage` | the language, if the game lists it, or a variant that it lists |
| `nn::settings::GetLanguageCode` | the language |
| `nn::oe::GetRegionCode`, `nn::settings::system::GetRegionCode` | the region |

Nothing runs in the background, and the system's own settings stay as they are. If a
game does not start with a changed locale, reset it in the app, or delete the
`subsdk` file that the app made (about 3 KB, `subsdk7` as a rule).

A Switch 1 game gets the module in two folders, its own ID and the same ID
starting with `04`, when both exist: with a Switch 2 Edition it runs as the latter.

### With other mods

The app never replaces or removes the files of other mods, and gives its module a
name that nothing else in the game's folder has: not the game itself, not loose
files in `exefs/`, not an `exefs.nsp`. It keeps away from `subsdk9`, the name that
most mods use, so that a mod can be added later too. LayeredFS then loads them all.

- A mod that changes the game's language by itself can win over the app, or lose.
- A mod that replaces the text or pictures of one language shows only in that
  language.
- A game has room for ten `subsdk` modules in all, its own and kaiHEN's included.

### Limits

- **HOME Menu logo (test, not yet proven):** under a game's Tools, the app can try to
  show that one game's logo in its chosen language on the HOME Menu. The system gives
  logos in its own language only, so its language changes while the HOME Menu is on
  the screen, and then changes back. For the HOME Menu to load the logo again, the
  game leaves it for three seconds, after asking: the system hides the game and shows
  it again. When that is not enough, there is a stronger way for an installed game,
  which **writes to the system memory**: the game leaves the console's game list and is
  put back as it was. For a game card, taking it out and putting it in again works.
  The game and its saves are not touched. If the app is stopped in between, it puts the
  game and the language back when it next starts. The HOME Menu goes back to the old
  logo when it reads it again later, such as after another game card. With "System
  default" chosen, the same brings the system's logo back. What happened is under Tools,
  and in `/config/ounce-locale-switcher/home-logo.log`.
- A game whose name the system does not give is listed by its ID, with the error
  code. Its locale can be changed all the same.
- 32-bit games cannot load the module. The app checks, and does not offer them.
- Text that a game does not contain cannot appear: many games ship other
  languages in other regions' versions.
- A game that asks for its language from code that it loads later (an NRO), or
  that reads the system's settings without the SDK, still sees the system's.

## Build

With [devkitPro](https://devkitpro.org/wiki/Getting_Started) and
[ounce-devkit](https://github.com/ouncebrew/ounce-devkit) installed, and
`switch-glfw`, `switch-glad`, `switch-glm` and `switch-zlib` from devkitPro:

```sh
git clone --recurse-submodules <this repository>
make
```

GitHub Actions does the same in devkitPro's image for every push. Pushing a tag
such as `v2.0.0` publishes a release.

## Testing

```sh
make && make -C tests/fixtures
pip install -r tests/requirements.txt
sh tests/run.sh
```

- `tests/test_core.cpp` tests the app's logic: languages, titles, and the files
  that it writes and removes.
- `tests/test_module.py` runs the real module in an emulated ARM64 process. It
  links the module with a stand-in game and SDK as the console's `rtld` does,
  then checks which locale the game sees.

Neither covers the console's own services, kaiHEN or a real game.

## Credits

- [HamletDuFromage](https://github.com/HamletDuFromage) for NX Locale Switcher,
  and [natinusala](https://github.com/natinusala) for the Borealis library.
- [ouncebrew](https://github.com/ouncebrew) for kaiHEN, libounce and OunceVK.
- [SciresM and Atmosphère](https://github.com/Atmosphere-NX/Atmosphere), whose
  per-game locale this imitates; [oss-rtld](https://github.com/Thog/oss-rtld) and
  [SaltyNX](https://github.com/masagrator/SaltyNX) for how games are linked.

GPL-3.0, like the original (`LICENSE`).
