# hildon-ui

The Hildon libraries and programs of Maemo for [Phorepoc OS](https://github.com/Phorepoc), from the sources that Maemo Leste keeps: widgets for touch screens, home screen widgets, and the control panel. They are packages for the 32-bit and the 64-bit PC and are not part of any Phorepoc OS image.

| Package | What is in it |
|---|---|
| `hildon-ui` | libhildon 2.2.30 (`phehildon.dll`), libhildondesktop 2.1.44 (`phehildondesktop.dll`), the sapwood theme engine, and `phehome.exe`, a reduced home screen with the applet manager of hildon-home |
| `hildon-settings` | the Hildon control panel with the applets Date and time, Regional settings, Display, Profiles and About device |
| `hildon-clock-widget`, `hildon-date-widget`, `hildon-status-widget` | widgets for the home screen: clock, date, free memory and storage |
| `hildon-ui-demo` | a program that shows the widgets of libhildon |

The upstream sources are downloaded at the commits in `recipes/pins.sh` and are not copied into this repository.

libhildon uses some libraries of Maemo that this system does not have. `os/src/phehildon/shims/` has the parts of GConf, libcanberra, libintl and libiphb that it calls; sounds play through the multimedia framework of the system.

`phewinreg.exe` is the window registry: GTK and Clutter programs publish their windows there, and a window manager such as [hildon-desktop](https://github.com/Phorepoc/hildon-desktop) shows them. The protocol is `phewinreg.h` in [core](https://github.com/Phorepoc/core).

## Building

The build runs in a container of the [toolchain](https://github.com/Phorepoc/toolchain), `ghcr.io/phorepoc/web`. The host needs Docker and `phe` from the [pdk](https://github.com/Phorepoc/pdk). Architectures are `x32` (the 32-bit PC) and `x64` (the 64-bit PC); a build tree is for one of them.

1. Clone the repositories next to each other:

   ```sh
   for r in pdk core cxxrt glib-symbian gtk-symbian dbus-symbian hildon-ui; do
     git clone https://github.com/Phorepoc/$r
   done
   ```

2. Say what is built, and in which container:

   ```sh
   export PHOREPOC_IMAGE=ghcr.io/phorepoc/web PHOREPOC_ARCH=x32
   PHOREPOC_ADAPTATIONS=
   for r in cxxrt glib-symbian gtk-symbian dbus-symbian hildon-ui; do
     PHOREPOC_ADAPTATIONS=$PHOREPOC_ADAPTATIONS${PHOREPOC_ADAPTATIONS:+:}$PWD/$r
   done
   export PHOREPOC_ADAPTATIONS
   . hildon-ui/package.conf
   ```

3. Get the source of the platform, and generate its headers:

   ```sh
   phe source fetch
   phe source export -a
   phe source mbg -a
   ```

4. Build the archives, then the components, then the package:

   ```sh
   phe image recipe prebuild
   phe component resources $COMPONENTS_x32
   phe component build -arch x32 $COMPONENTS_x32
   phe image recipe sis
   ```

The packages are in `build/sis/`. For the 64-bit PC, use `x64` in steps 2 and 4.

## Testing

The test programs are components as well:

| Program | What it tests |
|---|---|
| `phehildonwin` | the widgets of libhildon (the package `hildon-ui-demo`) |
| `phewinregtest` | the window registry, with the results in the system log |

## Installing and updating

Install the packages of [glib-symbian](https://github.com/Phorepoc/glib-symbian), [gtk-symbian](https://github.com/Phorepoc/gtk-symbian) and [dbus-symbian](https://github.com/Phorepoc/dbus-symbian) first, then `hildon-ui`, then the others. [hildon-theme-alpha](https://github.com/Phorepoc/hildon-theme-alpha) has the theme of Maemo Leste. Open the `.sis` files in File Manager, or install the packages from the Catalogue. A newer version is installed over the old one.

## Folders

| Folder | What |
|---|---|
| `os/src/` | the DLLs and programs, and the parts written for this system |
| `os/data/` | icons, `.desktop` files and other data of the packages |
| `catalogue/` | the texts of the packages |
| `recipes/` | versions, download, build, packages |
| `registry/` | the components for the build tools |
| `shell/` | the entry in Settings > Device > Device management > UI shell |

## Licence

Phorepoc's files are BSD-2-Clause ([LICENSE](LICENSE)). libhildon, libhildondesktop, the applet manager of hildon-home, the control panel and sapwood are LGPL-2.1. [NOTICE](NOTICE) names every part, [LICENSES](LICENSES) has the texts, and [SOURCE-OFFER.txt](SOURCE-OFFER.txt) says where the source of a package is. Every library is a DLL of its own that can be replaced.
