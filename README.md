# Wakka

Wakka is a JavOS software center for Arch Linux. It manages Arch Linux and AUR packages, local packages, updates, and system maintenance tools.

![Wakka window](https://cdn.kde.org/screenshots/plasma-wakka/plasma-wakka.png)

## Features

* Install and download software.
* Manage software sources, e.g. Flatpak repositories.
* Review and install system updates, including Arch, AUR, and Flatpak updates.
* Run system maintenance tasks and manage local packages.

## Support

For issues and suggestions, use the [GitHub issue tracker](https://github.com/JhonAndersonVelasco/Wakka/issues).

## Building

Build Wakka with CMake and Ninja. The Arch Linux package recipe is in `packaging/PKGBUILD`.

## Vendor Customization

Want to change the apps featured in the Editor’s Choice section? Add a configuration file named `/usr/share/wakka/featuredurlrc` that points to a JSON file patterned off the default one present at https://autoconfig.kde.org/wakka/featured-5.9.json:
```toml
[Software]
FeaturedListingURL="https://your-url-here/file.json"
```

## Contributing

Contributions are welcome. This project is maintained at [JhonAndersonVelasco/Wakka](https://github.com/JhonAndersonVelasco/Wakka).

* Open an issue for bugs or feature requests.
* Submit code changes as a pull request.
