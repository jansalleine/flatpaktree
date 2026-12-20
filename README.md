# Flatpak Tree - Dependency Analyzer

A command-line tool to analyze and visualize Flatpak applications and their runtime dependencies. Helps identify unused runtimes and optimize your Flatpak installation, especially useful for managing old NVIDIA driver versions.

## Goal

Flatpak applications often depend on runtimes (like `org.gnome.Platform`, `org.kde.Platform`) and SDKs. Over time, as you update applications and runtimes, old versions can accumulate on your system without being used. This tool helps you:

- **Visualize app-to-runtime dependencies** in a tree view
- **Identify unused runtimes** that can be safely removed
- **Track which applications use each runtime**
- **Manage old NVIDIA driver versions** automatically
- **Export data to JSON** for further analysis

## Features

### Dependency Tree View
Shows each installed application with its runtime, SDK, and extensions in a clean tree format.

```
HandBrake (fr.handbrake.ghb)  1.11.2
├── Runtime: org.gnome.Platform                (50)
├── SDK:     org.gnome.Sdk                     (50)
└── Extensions:
      ├── org.freedesktop.LinuxAudio.Plugins.LSP  (1.2.33)
      └── org.freedesktop.LinuxAudio.Plugins.MDA  (1.2.12)
```

### Unused Runtimes Summary
Categorized list of all unused runtimes that could be removed:

```
NVIDIA (GPU) (20 unused):
  • org.freedesktop.Platform.GL.nvidia-595-71-05
  • org.freedesktop.Platform.GL.nvidia-595-58-03
  ...

Audio Plugins (5 unused):
  • org.freedesktop.LinuxAudio.Plugins.Calf 0.90.9
  ...
```

### Runtimes with Apps
Inverse view showing which applications depend on each runtime:

```
org.gnome.Platform (50)
  ├── Flatseal (com.github.tchx84.Flatseal)  2.4.1
  ├── HandBrake (fr.handbrake.ghb)  1.11.2
  └── darktable (org.darktable.Darktable)  5.6.0

org.kde.Platform (6.10)
  ├── Easy Effects (com.github.wwmm.easyeffects)  8.2.8 [SDK]
  ├── OBS Studio (com.obsproject.Studio)  32.0.4
  ...
```

### Runtime Usage Summary
Sorted table with color-coded status:

```
Runtimes (sorted by usage):

Count  Runtime ID                                       Version         Comment
─────────────────────────────────────────────────────────────────────────────
  11   org.gnome.Platform                              50              required (SDK/runtime)
  12   org.kde.Platform                                6.10            required (SDK/runtime)
   2   freedesktop-sdk                                 25.08.14        required (SDK/runtime)
   0   org.freedesktop.Platform.GL.nvidia-595-71-05                    removable (old NVIDIA version)
```

Colors:
- **Green**: Required or in use
- **Yellow**: Optional (old versions)
- **Red**: Removable (unused)

### NVIDIA Driver Tracking
Automatically detects your current NVIDIA driver version from `/proc/driver/nvidia/version` and marks matching runtimes as "in use".

## Installation

### Prerequisites
- Linux system with Flatpak installed
- GNU Make
- C++17 compatible compiler (g++, clang)

### Build and install

Default install PREFIX is /usr/bin for global install.

```
$ make
$ sudo make install
```

Set PREFIX for user install, i.e.:

```
$ make
$ PREFIX="$HOME/.local/bin" make install
```


### Uninstall

```
$ sudo make uninstall
```

```
$ PREFIX="$HOME/.local/bin" make uninstall
```

## Usage

```
flatpaktree [options]
```

### Options

- `--no-color` - Disable colored output
- `--json` - Output all data as JSON (runtimes and apps)
- `--json-runtimes` - JSON output for runtimes only
- `--json-apps` - JSON output for applications only
- `--remove-unused-nvidia` - Automatically remove unused NVIDIA runtimes
- `--help` - Show help message

### Examples

**Show all dependencies:**
```
$ flatpaktree
```

**Export runtime data to JSON:**
```
$ flatpaktree --json-runtimes > runtimes.json
```

**Remove unused NVIDIA runtimes (dangerous!):**
```
$ flatpaktree --remove-unused-nvidia
```

**No color output (useful for piping):**
```
$ flatpaktree --no-color
```

## Output Sections

1. **Dependency Tree** - Each application with its runtime, SDK, and extensions
2. **Unused Runtimes** - Grouped by type (NVIDIA, OpenGL, Audio Plugins, etc.)
3. **Runtimes with Apps** - Inverse view: which apps use each runtime
4. **NVIDIA Detection** - Current driver version and matched runtimes
5. **Runtime Usage Summary** - Color-coded table sorted by usage count
6. **NVIDIA Runtime Summary** - NVIDIA-specific usage table

## How It Works

1. **Enumerate Apps**: Uses `flatpak list --app` to get all applications
2. **Enumerate Runtimes**: Uses `flatpak list --runtime` to get installed runtimes
3. **Extract Dependencies**: Calls `flatpak info` for each app to extract runtime/SDK info
4. **Parse Extensions**: Calls `flatpak info --show-extensions` for each app
5. **Link Data**: Correlates apps with their runtimes and counts usage
6. **NVIDIA Detection**: Reads `/proc/driver/nvidia/version` to mark current driver in use
7. **Classify Runtimes**: Applies logic to classify runtimes as "required", "optional", "removable"
8. **Generate Output**: Produces tree views, summaries, and optional JSON export

## Parsing Details

The tool uses reliable two-pass enumeration to handle Flatpak's variable output:

- **Pass 1**: Collects core data using tab-separated columns
- **Pass 2**: Correlates with display names via application ID matching

This handles multi-part app names and variable column widths gracefully.

## Notes

- **SDK Finding**: Some SDKs may not appear in the runtime list and trigger "No SDK found" messages. This is expected behavior.
- **Version Comparison**: OpenGL and openh264 runtimes are classified based on version number comparison to identify oldest vs. newest versions.
- **NVIDIA Matching**: NVIDIA driver versions can be in format `595.84` or `595.71.05`. The tool adapts to both.

## Examples of Cleanup

After reviewing the output, you can safely remove unused runtimes manually:

```
# Remove a specific unused NVIDIA runtime
$ flatpak uninstall -y org.freedesktop.Platform.GL.nvidia-595-71-05

# Remove all unused openh264 codecs
$ flatpak uninstall -y org.freedesktop.Platform.openh264

# Or let the tool do it
$ flatpaktree --remove-unused-nvidia
```

## License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.

## Author

Created as a utility for analyzing and optimizing Flatpak installations, especially useful for systems with many NVIDIA driver versions accumulated over time.
