# SwiftPkg

SwiftPkg is a pacman frontend for Arch Linux, written in C with GTK4. It needs no browser engine, daemon or third-party package backend.

## Build

```sh
sudo pacman -Syu --needed base-devel gtk4 vte4
make
./swiftpkg
```

Run it as your normal user. Install, remove and update call `sudo pacman`.

## Features

- Lists packages from your configured repositories and marks the ones you have installed.
- Search by package or repository name, and filter to installed or not installed.
- Shows repository, available version and installed version for the selected package.
- Install, reinstall, remove, or run a full system upgrade (`pacman -Syu`).
- Lists installed packages missing from the sync repositories under `local`.

Each transaction opens a terminal window running pacman, so you answer pacman's own prompts. Closing the window mid-run sends Ctrl-C. The package list reloads when pacman exits.

Reload rereads your local databases. To download fresh repository metadata, use Update system.

SwiftPkg calls pacman instead of linking libalpm, so your pacman.conf, signature checks and dependency resolution apply unchanged.

## Limits

SwiftPkg has no AUR or Flatpak support, shows no package descriptions, and reports no per-package progress in the GUI.

## Tests

```sh
make test
```

The parser tests need neither GTK nor pacman.

## License

GPL-3.0. See [LICENSE](LICENSE).
