# hypr-edge-tile

A matching **Hyprland `0.57+` zone-based tiling layout (`edgetile`)**, **edge drag-to-tile / top-center float plugin**, and **PyQt6 visual settings panel** (supporting both titlebar drags and `Super + Left-Click`).

## What's Included

1. **`edgetile` Tiling Layout (`HyprlandAPI::addTiledAlgo`)**
   - Divides your workspace into configurable layout zones (with built-in presets like *2-Column Split*, *Ultrawide 3-Column*, *Main + 2 Stack*, *2x2 Grid*, or custom zones).
   - Multiple windows in the same zone sub-tile cleanly (vertical or horizontal stack).
   - Supports Hyprland's native tiled drag-swap (`swapTargets` swaps zone slots), interactive resizing (`resizeTarget`), keyboard direction moves (`moveTargetInDirection`), and per-app auto-placement rules.

2. **Edge-Drag & Top-Center Float Controller**
   - **Floating window → configured edge / corner:** Shows the exact target zone preview and inserts the window directly into that zone in `edgetile` on release.
   - **Tiled window → center of top edge:** Shows an amber floating preview and detaches the window to floating on release.
   - **Tiled window dragged anywhere else:** Leaves Hyprland's normal tiled drag-swap untouched.

3. **Visual Settings Panel (`gui/edge_tile_settings.py`)**
   - Interactive visual zone editor (drag, resize, split horizontally/vertically, presets, gaps, stack direction).
   - Visual screen-edge configurator (enable/disable each of the 8 edges/corners + top-center float, map edges to layout zones or maximize, tune thresholds and preview colors).
   - Per-app rules editor with live **Pick Running App** (`hyprctl clients -j`) to set default zone, start-floating, when edge previews show, and per-app edge overrides.
   - Reads/writes `~/.config/hypr/edge-tile.json` and hot-reloads live via `hyprctl edgetile reload`.

## Install Plugin via `hyprpm`

```bash
hyprpm add file:///home/bsr/Projects/hypr-edge-tile
hyprpm enable edge-tile
hyprpm reload
```

> **Note (`hyprland-git` / offline):** If `hyprpm` should build against system headers (`/usr/include/hyprland`), run:
> ```bash
> hyprpm update --system-headers
> ```

Enable the matching tiling layout in `~/.config/hypr/hyprland.conf`:

```ini
general {
    layout = edgetile
}

exec-once = hyprpm reload -n
```

Or test live without editing your config first:

```bash
hyprctl keyword general:layout edgetile
```

## Launch the Visual Settings Panel

```bash
python3 /home/bsr/Projects/hypr-edge-tile/gui/edge_tile_settings.py
```

Or install it as `edge-tile-settings` in `~/.local/bin`:

```bash
make install-gui
```
