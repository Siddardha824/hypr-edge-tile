# hypr-edge-tile

A Hyprland `0.57+` plugin for drag-to-edge tiling and drag-to-top-center floating (supporting both titlebar drags and `Super + Left-Click`):

- **Floating window → any screen edge (`left`, `right`, `top`, `bottom`):** Shows a blue snap preview and inserts the window into Hyprland's tiling layout on release.
- **Tiled window → center of top edge (middle 40%):** Shows an amber floating preview and switches the window to floating on release.
- **Tiled window dragged anywhere else:** Leaves Hyprland's native tiled drag-swap behavior untouched.

## Install with `hyprpm`

From this local git repository:

```bash
hyprpm add file:///home/bsr/Projects/hypr-edge-tile
hyprpm enable edge-tile
hyprpm reload
```

> **Note (`hyprland-git` / offline):** If `hyprpm` needs to build against your system-installed headers (`/usr/include/hyprland`) instead of cloning Hyprland sources, run:
> ```bash
> hyprpm update --system-headers
> ```

To auto-load `hyprpm` plugins on startup, add to `~/.config/hypr/hyprland.conf`:

```ini
exec-once = hyprpm reload -n
```

Whenever you update this repository, run `hyprpm update` (or `hyprpm update --system-headers`).

## Manual Build (Optional)

```bash
make all
hyprctl plugin load "$PWD/edge-tile.so"
```
