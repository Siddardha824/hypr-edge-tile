#!/usr/bin/env python3
"""Visual settings & layout designer for hypr-edge-tile."""

from __future__ import annotations

import copy
import json
import os
import subprocess
import sys
from pathlib import Path
from typing import Any

from PyQt6.QtCore import QPointF, QRectF, Qt, pyqtSignal
from PyQt6.QtGui import QColor, QFont, QPainter, QPen
from PyQt6.QtWidgets import (
    QApplication,
    QCheckBox,
    QColorDialog,
    QComboBox,
    QDialog,
    QDialogButtonBox,
    QDoubleSpinBox,
    QFormLayout,
    QFrame,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QInputDialog,
    QLabel,
    QLineEdit,
    QListWidget,
    QListWidgetItem,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QScrollArea,
    QSpinBox,
    QSplitter,
    QTabWidget,
    QVBoxLayout,
    QWidget,
)

EDGE_KEYS = [
    ("left", "Left Edge"),
    ("right", "Right Edge"),
    ("top", "Top Edge"),
    ("bottom", "Bottom Edge"),
    ("top_left", "Top-Left Corner"),
    ("top_right", "Top-Right Corner"),
    ("bottom_left", "Bottom-Left Corner"),
    ("bottom_right", "Bottom-Right Corner"),
]

ZONE_PALETTE = [
    QColor("#59a6ff"),
    QColor("#7ee787"),
    QColor("#d2a8ff"),
    QColor("#ffa657"),
    QColor("#ff7b72"),
    QColor("#79c0ff"),
    QColor("#a5d6ff"),
    QColor("#f2cc60"),
]


def config_path() -> Path:
    xdg = os.environ.get("XDG_CONFIG_HOME")
    base = Path(xdg) if xdg else Path.home() / ".config"
    return base / "hypr" / "edge-tile.json"


def default_config() -> dict[str, Any]:
    return {
        "auto_activate_layout": True,
        "use_hyprland_gaps": True,
        "active_layout": "2-Column Split",
        "layouts": {
            "2-Column Split": {
                "gap": 8,
                "stack_direction": "vertical",
                "zones": [
                    {"id": 0, "name": "Left", "x": 0.0, "y": 0.0, "w": 0.5, "h": 1.0},
                    {"id": 1, "name": "Right", "x": 0.5, "y": 0.0, "w": 0.5, "h": 1.0},
                ],
            },
            "Ultrawide 3-Column": {
                "gap": 8,
                "stack_direction": "vertical",
                "zones": [
                    {"id": 0, "name": "Left", "x": 0.0, "y": 0.0, "w": 0.25, "h": 1.0},
                    {"id": 1, "name": "Center", "x": 0.25, "y": 0.0, "w": 0.5, "h": 1.0},
                    {"id": 2, "name": "Right", "x": 0.75, "y": 0.0, "w": 0.25, "h": 1.0},
                ],
            },
            "Main + 2 Stack": {
                "gap": 8,
                "stack_direction": "vertical",
                "zones": [
                    {"id": 0, "name": "Main", "x": 0.0, "y": 0.0, "w": 0.6, "h": 1.0},
                    {"id": 1, "name": "Top Right", "x": 0.6, "y": 0.0, "w": 0.4, "h": 0.5},
                    {"id": 2, "name": "Bottom Right", "x": 0.6, "y": 0.5, "w": 0.4, "h": 0.5},
                ],
            },
            "2x2 Grid": {
                "gap": 8,
                "stack_direction": "vertical",
                "zones": [
                    {"id": 0, "name": "Top Left", "x": 0.0, "y": 0.0, "w": 0.5, "h": 0.5},
                    {"id": 1, "name": "Top Right", "x": 0.5, "y": 0.0, "w": 0.5, "h": 0.5},
                    {"id": 2, "name": "Bottom Left", "x": 0.0, "y": 0.5, "w": 0.5, "h": 0.5},
                    {"id": 3, "name": "Bottom Right", "x": 0.5, "y": 0.5, "w": 0.5, "h": 0.5},
                ],
            },
        },
        "edges": {
            "threshold_px": 24.0,
            "corner_size_pct": 0.18,
            "top_center_start_pct": 0.30,
            "top_center_end_pct": 0.70,
            "floating_drag": {
                "left": {"enabled": True, "mode": "tile_zone", "zone": 0},
                "right": {"enabled": True, "mode": "tile_zone", "zone": 1},
                "top": {"enabled": True, "mode": "tile_zone", "zone": 0},
                "bottom": {"enabled": True, "mode": "tile_zone", "zone": 1},
                "top_left": {"enabled": False, "mode": "tile_zone", "zone": 0},
                "top_right": {"enabled": False, "mode": "tile_zone", "zone": 1},
                "bottom_left": {"enabled": False, "mode": "tile_zone", "zone": 0},
                "bottom_right": {"enabled": False, "mode": "tile_zone", "zone": 1},
            },
            "tiled_drag": {
                "top_center_float": {"enabled": True, "float_w_pct": 0.60, "float_h_pct": 0.70}
            },
        },
        "preview": {
            "tile_color": "#59a6ff47",
            "float_color": "#f2b34042",
            "rounding": 10.0,
        },
        "app_rules": [],
    }


def deep_merge(defaults: dict[str, Any], loaded: dict[str, Any]) -> dict[str, Any]:
    out = copy.deepcopy(defaults)
    for k, v in loaded.items():
        if isinstance(v, dict) and isinstance(out.get(k), dict) and k != "layouts":
            out[k] = deep_merge(out[k], v)
        else:
            out[k] = v
    return out


def hex_to_qcolor(hex_str: str, fallback: QColor) -> QColor:
    s = hex_str.lstrip("#")
    if len(s) == 6:
        s += "ff"
    if len(s) != 8:
        return fallback
    try:
        r = int(s[0:2], 16)
        g = int(s[2:4], 16)
        b = int(s[4:6], 16)
        a = int(s[6:8], 16)
        return QColor(r, g, b, a)
    except ValueError:
        return fallback


def qcolor_to_hex(c: QColor) -> str:
    return f"#{c.red():02x}{c.green():02x}{c.blue():02x}{c.alpha():02x}"


def run_hyprctl(args: list[str]) -> tuple[bool, str]:
    try:
        res = subprocess.run(["hyprctl", *args], capture_output=True, text=True, timeout=3)
        output = (res.stdout or res.stderr).strip()
        return res.returncode == 0, output
    except Exception as exc:
        return False, str(exc)


class LayoutCanvasWidget(QWidget):
    """Interactive 16:9 zone layout designer & preview canvas."""

    zoneSelected = pyqtSignal(int)
    zonesChanged = pyqtSignal()

    def __init__(self, editable: bool = True, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.editable = editable
        self.zones: list[dict[str, Any]] = []
        self.selected_idx: int = 0
        self.highlighted_idx: int | None = None
        self.gap_px: int = 8
        self._drag_mode: str | None = None
        self._drag_start = QPointF()
        self._orig_zone: dict[str, Any] | None = None
        self.setMinimumSize(360, 220)
        self.setMouseTracking(True)

    def set_layout_data(self, zones: list[dict[str, Any]], gap_px: int = 8, selected: int | None = None) -> None:
        self.zones = zones
        self.gap_px = gap_px
        if selected is not None:
            self.selected_idx = selected
        if self.zones:
            self.selected_idx = max(0, min(self.selected_idx, len(self.zones) - 1))
        else:
            self.selected_idx = -1
        self.update()

    def set_highlight(self, zone_idx: int | None) -> None:
        self.highlighted_idx = zone_idx
        self.update()

    def _screen_rect(self) -> QRectF:
        pad = 14.0
        avail_w = max(40.0, self.width() - pad * 2)
        avail_h = max(40.0, self.height() - pad * 2)
        target_ratio = 16.0 / 9.0
        if avail_w / avail_h > target_ratio:
            h = avail_h
            w = h * target_ratio
        else:
            w = avail_w
            h = w / target_ratio
        x = (self.width() - w) * 0.5
        y = (self.height() - h) * 0.5
        return QRectF(x, y, w, h)

    def _zone_rect(self, screen: QRectF, z: dict[str, Any]) -> QRectF:
        inset = max(2.0, min(10.0, self.gap_px * 0.5))
        return QRectF(
            screen.x() + z["x"] * screen.width() + inset,
            screen.y() + z["y"] * screen.height() + inset,
            max(12.0, z["w"] * screen.width() - inset * 2),
            max(12.0, z["h"] * screen.height() - inset * 2),
        )

    def _hit_handle(self, rect: QRectF, pos: QPointF) -> str | None:
        m = 9.0
        left = abs(pos.x() - rect.left()) <= m
        right = abs(pos.x() - rect.right()) <= m
        top = abs(pos.y() - rect.top()) <= m
        bottom = abs(pos.y() - rect.bottom()) <= m
        if top and left:
            return "tl"
        if top and right:
            return "tr"
        if bottom and left:
            return "bl"
        if bottom and right:
            return "br"
        if left and rect.top() <= pos.y() <= rect.bottom():
            return "l"
        if right and rect.top() <= pos.y() <= rect.bottom():
            return "r"
        if top and rect.left() <= pos.x() <= rect.right():
            return "t"
        if bottom and rect.left() <= pos.x() <= rect.right():
            return "b"
        if rect.contains(pos):
            return "move"
        return None

    def paintEvent(self, _event) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)

        scr = self._screen_rect()
        p.setPen(QPen(QColor("#30363d"), 2))
        p.setBrush(QColor("#11161d"))
        p.drawRoundedRect(scr, 10, 10)

        # Subtle 10% guide grid
        p.setPen(QPen(QColor("#1c232d"), 1, Qt.PenStyle.DotLine))
        for step in range(1, 10):
            gx = scr.x() + scr.width() * (step / 10.0)
            gy = scr.y() + scr.height() * (step / 10.0)
            p.drawLine(QPointF(gx, scr.top()), QPointF(gx, scr.bottom()))
            p.drawLine(QPointF(scr.left(), gy), QPointF(scr.right(), gy))

        for i, z in enumerate(self.zones):
            r = self._zone_rect(scr, z)
            base = ZONE_PALETTE[i % len(ZONE_PALETTE)]
            fill = QColor(base)
            is_sel = self.editable and i == self.selected_idx
            is_hi = self.highlighted_idx is not None and i == self.highlighted_idx

            if is_hi:
                fill.setAlpha(135)
                border = QPen(QColor("#ffffff"), 2.5)
            elif is_sel:
                fill.setAlpha(95)
                border = QPen(base.lighter(135), 2.5)
            else:
                fill.setAlpha(45)
                border = QPen(base, 1.5)

            p.setPen(border)
            p.setBrush(fill)
            p.drawRoundedRect(r, 7, 7)

            p.setPen(QColor("#e6edf3"))
            font = QFont()
            font.setBold(True)
            font.setPointSize(10 if self.editable else 8)
            p.setFont(font)
            label = f"Zone {i}: {z.get('name', '')}"
            dims = f"{round(z['w'] * 100)}% × {round(z['h'] * 100)}%"
            p.drawText(r.adjusted(6, 6, -6, -6), Qt.AlignmentFlag.AlignCenter, f"{label}\n{dims}")

            if is_sel:
                p.setBrush(QColor("#ffffff"))
                p.setPen(QPen(base.darker(140), 1))
                for pt in (r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()):
                    p.drawEllipse(pt, 4.5, 4.5)

    def mousePressEvent(self, event) -> None:
        if not self.editable or event.button() != Qt.MouseButton.LeftButton:
            return
        scr = self._screen_rect()
        pos = event.position()

        # Check selected zone handles first, then any zone
        order = ([self.selected_idx] if 0 <= self.selected_idx < len(self.zones) else []) + [
            i for i in range(len(self.zones) - 1, -1, -1) if i != self.selected_idx
        ]
        for idx in order:
            r = self._zone_rect(scr, self.zones[idx])
            hit = self._hit_handle(r, pos)
            if hit:
                self.selected_idx = idx
                self._drag_mode = hit
                self._drag_start = pos
                self._orig_zone = dict(self.zones[idx])
                self.zoneSelected.emit(idx)
                self.update()
                return

    def mouseMoveEvent(self, event) -> None:
        if not self.editable:
            return
        scr = self._screen_rect()
        pos = event.position()

        if self._drag_mode and self._orig_zone and 0 <= self.selected_idx < len(self.zones):
            snap = 0.01 if (event.modifiers() & Qt.KeyboardModifier.ShiftModifier) else 0.05
            dx = (pos.x() - self._drag_start.x()) / max(1.0, scr.width())
            dy = (pos.y() - self._drag_start.y()) / max(1.0, scr.height())
            oz = self._orig_zone
            z = self.zones[self.selected_idx]

            def q(val: float) -> float:
                return round(val / snap) * snap

            if self._drag_mode == "move":
                z["x"] = max(0.0, min(1.0 - oz["w"], q(oz["x"] + dx)))
                z["y"] = max(0.0, min(1.0 - oz["h"], q(oz["y"] + dy)))
            else:
                x0, y0 = oz["x"], oz["y"]
                x1, y1 = oz["x"] + oz["w"], oz["y"] + oz["h"]
                if "l" in self._drag_mode:
                    x0 = max(0.0, min(x1 - 0.1, q(x0 + dx)))
                if "r" in self._drag_mode:
                    x1 = min(1.0, max(x0 + 0.1, q(x1 + dx)))
                if "t" in self._drag_mode:
                    y0 = max(0.0, min(y1 - 0.1, q(y0 + dy)))
                if "b" in self._drag_mode:
                    y1 = min(1.0, max(y0 + 0.1, q(y1 + dy)))
                z["x"] = round(x0, 3)
                z["y"] = round(y0, 3)
                z["w"] = round(x1 - x0, 3)
                z["h"] = round(y1 - y0, 3)

            self.zonesChanged.emit()
            self.update()
            return

        if 0 <= self.selected_idx < len(self.zones):
            hit = self._hit_handle(self._zone_rect(scr, self.zones[self.selected_idx]), pos)
            cursor_map = {
                "tl": Qt.CursorShape.SizeFDiagCursor,
                "br": Qt.CursorShape.SizeFDiagCursor,
                "tr": Qt.CursorShape.SizeBDiagCursor,
                "bl": Qt.CursorShape.SizeBDiagCursor,
                "l": Qt.CursorShape.SizeHorCursor,
                "r": Qt.CursorShape.SizeHorCursor,
                "t": Qt.CursorShape.SizeVerCursor,
                "b": Qt.CursorShape.SizeVerCursor,
                "move": Qt.CursorShape.SizeAllCursor,
            }
            self.setCursor(cursor_map.get(hit, Qt.CursorShape.ArrowCursor))

    def mouseReleaseEvent(self, _event) -> None:
        self._drag_mode = None
        self._orig_zone = None


class EdgeMapWidget(QWidget):
    """Clickable perimeter map for all 8 edge/corner drops + top-center float."""

    edgeSelected = pyqtSignal(str)

    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.selected_key: str = "left"
        self.edges_cfg: dict[str, Any] = {}
        self.setMinimumSize(360, 220)

    def set_edges(self, edges_cfg: dict[str, Any]) -> None:
        self.edges_cfg = edges_cfg
        self.update()

    def _edge_rects(self) -> dict[str, QRectF]:
        m = 12.0
        w = max(120.0, self.width() - m * 2)
        h = max(100.0, self.height() - m * 2)
        cw = w * 0.22
        ch = h * 0.22
        bw = 32.0
        bh = 28.0
        tc_w = w * 0.32
        tc_x = m + (w - tc_w) * 0.5
        return {
            "top_left": QRectF(m, m, cw, bh),
            "top": QRectF(m + cw + 4, m, (tc_x - (m + cw + 8)), bh),
            "top_center_float": QRectF(tc_x, m, tc_w, bh),
            "top_right": QRectF(m + w - cw, m, cw, bh),
            "left": QRectF(m, m + ch, bw, h - ch * 2),
            "right": QRectF(m + w - bw, m + ch, bw, h - ch * 2),
            "bottom_left": QRectF(m, m + h - bh, cw, bh),
            "bottom": QRectF(m + cw + 4, m + h - bh, w - cw * 2 - 8, bh),
            "bottom_right": QRectF(m + w - cw, m + h - bh, cw, bh),
        }

    def paintEvent(self, _event) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)

        scr = QRectF(12, 12, max(120, self.width() - 24), max(100, self.height() - 24))
        p.setPen(QPen(QColor("#30363d"), 2))
        p.setBrush(QColor("#11161d"))
        p.drawRoundedRect(scr, 10, 10)

        p.setPen(QColor("#8b949e"))
        p.drawText(scr, Qt.AlignmentFlag.AlignCenter, "Click any screen edge or corner\nto configure drag behavior")

        fd = self.edges_cfg.get("floating_drag", {})
        td = self.edges_cfg.get("tiled_drag", {}).get("top_center_float", {})

        labels = {
            "left": "L",
            "right": "R",
            "top": "Top",
            "bottom": "Bottom",
            "top_left": "TL",
            "top_right": "TR",
            "bottom_left": "BL",
            "bottom_right": "BR",
            "top_center_float": "Top-Center Float",
        }

        for key, rect in self._edge_rects().items():
            if key == "top_center_float":
                enabled = bool(td.get("enabled", True))
                base = QColor("#f2b340")
            else:
                info = fd.get(key, {})
                enabled = bool(info.get("enabled", False)) and info.get("mode") != "none"
                base = QColor("#59a6ff")

            fill = QColor(base if enabled else "#30363d")
            fill.setAlpha(150 if key == self.selected_key else (90 if enabled else 55))
            pen = QPen(QColor("#ffffff") if key == self.selected_key else (base if enabled else QColor("#484f58")), 2 if key == self.selected_key else 1)

            p.setPen(pen)
            p.setBrush(fill)
            p.drawRoundedRect(rect, 5, 5)

            text = labels[key]
            if key != "top_center_float" and enabled:
                info = fd.get(key, {})
                text += " · MAX" if info.get("mode") == "maximize" else f" · Z{info.get('zone', 0)}"

            p.setPen(QColor("#f0f6fc") if enabled or key == self.selected_key else QColor("#8b949e"))
            f = QFont()
            f.setPointSize(8)
            f.setBold(key == self.selected_key)
            p.setFont(f)
            p.drawText(rect, Qt.AlignmentFlag.AlignCenter, text)

    def mousePressEvent(self, event) -> None:
        if event.button() != Qt.MouseButton.LeftButton:
            return
        pos = event.position()
        for key, rect in self._edge_rects().items():
            if rect.contains(pos):
                self.selected_key = key
                self.edgeSelected.emit(key)
                self.update()
                return


class RunningAppsDialog(QDialog):
    """Pick a window from `hyprctl clients -j` to populate an app rule."""

    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle("Pick Running Application")
        self.resize(480, 340)
        self.selected_class = ""
        self.selected_title = ""

        layout = QVBoxLayout(self)
        self.list_widget = QListWidget()
        layout.addWidget(self.list_widget)

        ok, out = run_hyprctl(["clients", "-j"])
        if ok:
            try:
                clients = json.loads(out)
                seen = set()
                for c in clients:
                    cls = c.get("class") or c.get("initialClass") or ""
                    title = c.get("title") or ""
                    if not cls and not title:
                        continue
                    key = (cls, title)
                    if key in seen:
                        continue
                    seen.add(key)
                    item = QListWidgetItem(f"{cls or '<no class>'}  —  {title[:60]}")
                    item.setData(Qt.ItemDataRole.UserRole, (cls, title))
                    self.list_widget.addItem(item)
            except json.JSONDecodeError:
                pass

        if self.list_widget.count() == 0:
            self.list_widget.addItem("No running Hyprland clients detected (or hyprctl unavailable)")
            self.list_widget.setEnabled(False)

        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(self._accept)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)
        self.list_widget.itemDoubleClicked.connect(lambda _item: self._accept())

    def _accept(self) -> None:
        item = self.list_widget.currentItem()
        if item and self.list_widget.isEnabled():
            data = item.data(Qt.ItemDataRole.UserRole)
            if data:
                self.selected_class, self.selected_title = data
        self.accept()


class EdgeTileSettingsWindow(QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("Hypr Edge-Tile Settings")
        self.resize(1020, 700)
        self.cfg = self._load_config()
        self._loading_ui = False

        self._apply_dark_theme()
        self._build_ui()
        self._refresh_all()

    def _apply_dark_theme(self) -> None:
        self.setStyleSheet("""
            QMainWindow, QWidget { background: #0d1117; color: #e6edf3; font-size: 13px; }
            QGroupBox { border: 1px solid #30363d; border-radius: 8px; margin-top: 10px; padding-top: 14px; font-weight: bold; }
            QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 6px; color: #79c0ff; }
            QTabWidget::pane { border: 1px solid #30363d; border-radius: 8px; background: #0d1117; }
            QTabBar::tab { background: #161b22; color: #8b949e; padding: 8px 18px; border-top-left-radius: 6px; border-top-right-radius: 6px; margin-right: 4px; }
            QTabBar::tab:selected { background: #21262d; color: #f0f6fc; font-weight: bold; }
            QPushButton { background: #21262d; border: 1px solid #30363d; border-radius: 6px; padding: 6px 12px; color: #e6edf3; }
            QPushButton:hover { background: #30363d; }
            QPushButton#PrimaryBtn { background: #1f6feb; border-color: #388bfd; font-weight: bold; }
            QPushButton#PrimaryBtn:hover { background: #388bfd; }
            QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QListWidget {
                background: #161b22; border: 1px solid #30363d; border-radius: 6px; padding: 4px 8px; color: #e6edf3;
            }
            QListWidget::item:selected { background: #1f6feb; color: #ffffff; }
        """)

    def _load_config(self) -> dict[str, Any]:
        p = config_path()
        defs = default_config()
        if not p.exists():
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(json.dumps(defs, indent=2) + "\n")
            return defs
        try:
            loaded = json.loads(p.read_text())
            merged = deep_merge(defs, loaded)
            if not merged.get("layouts"):
                merged["layouts"] = defs["layouts"]
            return merged
        except Exception as exc:
            QMessageBox.warning(self, "Config Warning", f"Failed to parse {p}:\n{exc}\nUsing defaults.")
            return defs

    def _current_layout_dict(self) -> dict[str, Any]:
        name = self.cfg.get("active_layout", "")
        layouts = self.cfg["layouts"]
        if name not in layouts:
            name = next(iter(layouts))
            self.cfg["active_layout"] = name
        return layouts[name]

    def _build_ui(self) -> None:
        root = QWidget()
        self.setCentralWidget(root)
        vbox = QVBoxLayout(root)
        vbox.setContentsMargins(12, 12, 12, 12)
        vbox.setSpacing(10)

        # Top preset bar
        top_bar = QHBoxLayout()
        top_bar.addWidget(QLabel("Active Layout:"))
        self.preset_combo = QComboBox()
        self.preset_combo.currentTextChanged.connect(self._on_preset_selected)
        top_bar.addWidget(self.preset_combo, 1)

        btn_new_preset = QPushButton("+ New Preset")
        btn_new_preset.clicked.connect(self._on_new_preset)
        btn_del_preset = QPushButton("Delete Preset")
        btn_del_preset.clicked.connect(self._on_delete_preset)
        btn_activate_hl = QPushButton("Use edgetile in Hyprland")
        btn_activate_hl.clicked.connect(self._on_activate_layout)
        self.hl_layout_badge = QLabel("Hyprland: unknown")
        self.hl_layout_badge.setStyleSheet("padding: 4px 8px; border-radius: 5px; background: #161b22; color: #8b949e;")
        top_bar.addWidget(btn_new_preset)
        top_bar.addWidget(btn_del_preset)
        top_bar.addWidget(btn_activate_hl)
        top_bar.addWidget(self.hl_layout_badge)
        vbox.addLayout(top_bar)

        # Main Tabs
        self.tabs = QTabWidget()
        vbox.addWidget(self.tabs, 1)

        self.tabs.addTab(self._build_layout_tab(), "1. Tiling Layout Designer")
        self.tabs.addTab(self._build_edges_tab(), "2. Edge Drag & Preview Rules")
        self.tabs.addTab(self._build_apps_tab(), "3. App Layout & Drag Rules")

        # Bottom action bar
        bot = QHBoxLayout()
        self.path_label = QLabel(f"Config: {config_path()}")
        self.path_label.setStyleSheet("color: #8b949e;")
        bot.addWidget(self.path_label, 1)

        btn_reload = QPushButton("Reload Disk")
        btn_reload.clicked.connect(self._on_reload_disk)
        btn_save = QPushButton("Save")
        btn_save.clicked.connect(lambda: self._save_config(apply_live=False))
        btn_apply = QPushButton("Save && Apply Live")
        btn_apply.setObjectName("PrimaryBtn")
        btn_apply.clicked.connect(lambda: self._save_config(apply_live=True))

        bot.addWidget(btn_reload)
        bot.addWidget(btn_save)
        bot.addWidget(btn_apply)
        vbox.addLayout(bot)

        self.statusBar().showMessage("Ready")

    def _build_layout_tab(self) -> QWidget:
        w = QWidget()
        hbox = QHBoxLayout(w)

        left = QVBoxLayout()
        self.layout_canvas = LayoutCanvasWidget(editable=True)
        self.layout_canvas.zoneSelected.connect(self._sync_zone_inspector)
        self.layout_canvas.zonesChanged.connect(self._on_canvas_zones_changed)
        left.addWidget(self.layout_canvas, 1)

        hint = QLabel("Tip: Drag a zone to move, drag edges/corners to resize (hold Shift for 1% precision).")
        hint.setStyleSheet("color: #8b949e;")
        left.addWidget(hint)
        hbox.addLayout(left, 3)

        right = QVBoxLayout()
        layout_grp = QGroupBox("Layout Options")
        lform = QFormLayout(layout_grp)
        self.use_hl_gaps_chk = QCheckBox("Use Hyprland gaps (gaps_in / gaps_out)")
        self.use_hl_gaps_chk.stateChanged.connect(self._on_layout_opts_changed)
        self.gap_spin = QSpinBox()
        self.gap_spin.setRange(0, 64)
        self.gap_spin.valueChanged.connect(self._on_layout_opts_changed)
        self.stack_combo = QComboBox()
        self.stack_combo.addItems(["vertical", "horizontal"])
        self.stack_combo.currentTextChanged.connect(self._on_layout_opts_changed)
        self.auto_activate_chk = QCheckBox("Auto-activate edgetile on load/reload")
        self.auto_activate_chk.stateChanged.connect(self._on_layout_opts_changed)
        lform.addRow(self.use_hl_gaps_chk)
        lform.addRow("Custom Zone Gap (px):", self.gap_spin)
        lform.addRow("Multi-Window Stack:", self.stack_combo)
        lform.addRow(self.auto_activate_chk)
        right.addWidget(layout_grp)

        zone_grp = QGroupBox("Selected Zone")
        zform = QFormLayout(zone_grp)
        self.z_name = QLineEdit()
        self.z_name.textChanged.connect(self._on_zone_fields_changed)
        self.z_x = QSpinBox()
        self.z_y = QSpinBox()
        self.z_w = QSpinBox()
        self.z_h = QSpinBox()
        for sp, lo, hi in ((self.z_x, 0, 90), (self.z_y, 0, 90), (self.z_w, 10, 100), (self.z_h, 10, 100)):
            sp.setRange(lo, hi)
            sp.setSuffix(" %")
            sp.valueChanged.connect(self._on_zone_fields_changed)

        zform.addRow("Zone Name:", self.z_name)
        zform.addRow("X:", self.z_x)
        zform.addRow("Y:", self.z_y)
        zform.addRow("Width:", self.z_w)
        zform.addRow("Height:", self.z_h)

        zbtns = QGridLayout()
        b_split_h = QPushButton("Split Horizontal")
        b_split_h.clicked.connect(lambda: self._split_selected_zone(horizontal=True))
        b_split_v = QPushButton("Split Vertical")
        b_split_v.clicked.connect(lambda: self._split_selected_zone(horizontal=False))
        b_add = QPushButton("+ Add Zone")
        b_add.clicked.connect(self._add_zone)
        b_del = QPushButton("Delete Zone")
        b_del.clicked.connect(self._delete_selected_zone)
        zbtns.addWidget(b_split_h, 0, 0)
        zbtns.addWidget(b_split_v, 0, 1)
        zbtns.addWidget(b_add, 1, 0)
        zbtns.addWidget(b_del, 1, 1)
        zform.addRow(zbtns)
        right.addWidget(zone_grp)
        right.addStretch(1)

        hbox.addLayout(right, 2)
        return w

    def _build_edges_tab(self) -> QWidget:
        w = QWidget()
        hbox = QHBoxLayout(w)

        left = QVBoxLayout()
        self.edge_map = EdgeMapWidget()
        self.edge_map.edgeSelected.connect(self._on_edge_selected)
        left.addWidget(self.edge_map, 2)

        prev_grp = QGroupBox("Target Zone Preview")
        pv_lay = QVBoxLayout(prev_grp)
        self.edge_zone_preview = LayoutCanvasWidget(editable=False)
        self.edge_zone_preview.setMinimumHeight(140)
        pv_lay.addWidget(self.edge_zone_preview)
        left.addWidget(prev_grp, 1)
        hbox.addLayout(left, 3)

        right = QVBoxLayout()
        self.edge_sel_grp = QGroupBox("Selected Edge Action")
        ef = QFormLayout(self.edge_sel_grp)
        self.edge_enabled = QCheckBox("Enable trigger on this edge")
        self.edge_enabled.stateChanged.connect(self._on_edge_fields_changed)
        self.edge_mode = QComboBox()
        self.edge_mode.addItem("Tile into Zone", "tile_zone")
        self.edge_mode.addItem("Maximize Window", "maximize")
        self.edge_mode.currentIndexChanged.connect(self._on_edge_fields_changed)
        self.edge_zone_combo = QComboBox()
        self.edge_zone_combo.currentIndexChanged.connect(self._on_edge_fields_changed)

        self.float_w_spin = QSpinBox()
        self.float_w_spin.setRange(20, 95)
        self.float_w_spin.setSuffix(" %")
        self.float_w_spin.valueChanged.connect(self._on_edge_fields_changed)
        self.float_h_spin = QSpinBox()
        self.float_h_spin.setRange(20, 95)
        self.float_h_spin.setSuffix(" %")
        self.float_h_spin.valueChanged.connect(self._on_edge_fields_changed)

        ef.addRow(self.edge_enabled)
        ef.addRow("Action:", self.edge_mode)
        ef.addRow("Target Zone:", self.edge_zone_combo)
        ef.addRow("Float Width:", self.float_w_spin)
        ef.addRow("Float Height:", self.float_h_spin)
        right.addWidget(self.edge_sel_grp)

        sens_grp = QGroupBox("When to Trigger & Preview Look")
        sf = QFormLayout(sens_grp)
        self.thresh_spin = QSpinBox()
        self.thresh_spin.setRange(4, 96)
        self.thresh_spin.setSuffix(" px")
        self.thresh_spin.valueChanged.connect(self._on_global_edge_settings_changed)

        self.corner_spin = QSpinBox()
        self.corner_spin.setRange(0, 45)
        self.corner_spin.setSuffix(" %")
        self.corner_spin.valueChanged.connect(self._on_global_edge_settings_changed)

        self.tc_start_spin = QSpinBox()
        self.tc_start_spin.setRange(0, 80)
        self.tc_start_spin.setSuffix(" %")
        self.tc_start_spin.valueChanged.connect(self._on_global_edge_settings_changed)

        self.tc_end_spin = QSpinBox()
        self.tc_end_spin.setRange(20, 100)
        self.tc_end_spin.setSuffix(" %")
        self.tc_end_spin.valueChanged.connect(self._on_global_edge_settings_changed)

        self.round_spin = QSpinBox()
        self.round_spin.setRange(0, 32)
        self.round_spin.setSuffix(" px")
        self.round_spin.valueChanged.connect(self._on_global_edge_settings_changed)

        self.btn_tile_col = QPushButton("Pick Tile Preview Color")
        self.btn_tile_col.clicked.connect(lambda: self._pick_color("tile_color"))
        self.btn_float_col = QPushButton("Pick Float Preview Color")
        self.btn_float_col.clicked.connect(lambda: self._pick_color("float_color"))

        sf.addRow("Edge Threshold:", self.thresh_spin)
        sf.addRow("Corner Band:", self.corner_spin)
        sf.addRow("Top-Center Start:", self.tc_start_spin)
        sf.addRow("Top-Center End:", self.tc_end_spin)
        sf.addRow("Preview Rounding:", self.round_spin)
        sf.addRow(self.btn_tile_col)
        sf.addRow(self.btn_float_col)
        right.addWidget(sens_grp)
        right.addStretch(1)

        hbox.addLayout(right, 2)
        return w

    def _build_apps_tab(self) -> QWidget:
        w = QWidget()
        splitter = QSplitter(Qt.Orientation.Horizontal)
        outer = QHBoxLayout(w)
        outer.addWidget(splitter)

        left_w = QWidget()
        lv = QVBoxLayout(left_w)
        self.rule_list = QListWidget()
        self.rule_list.currentRowChanged.connect(self._sync_rule_editor)
        lv.addWidget(self.rule_list, 1)

        lbtns = QHBoxLayout()
        b_add = QPushButton("+ Add Rule")
        b_add.clicked.connect(self._add_app_rule)
        b_pick = QPushButton("Pick Running App...")
        b_pick.clicked.connect(self._pick_running_app)
        b_del = QPushButton("Delete")
        b_del.clicked.connect(self._delete_app_rule)
        lbtns.addWidget(b_add)
        lbtns.addWidget(b_pick)
        lbtns.addWidget(b_del)
        lv.addLayout(lbtns)
        splitter.addWidget(left_w)

        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setFrameShape(QFrame.Shape.NoFrame)
        right_w = QWidget()
        rv = QVBoxLayout(right_w)

        match_grp = QGroupBox("App Match & Tiling Behavior")
        mf = QFormLayout(match_grp)
        self.r_enabled = QCheckBox("Rule enabled")
        self.r_name = QLineEdit()
        self.r_class = QLineEdit()
        self.r_class.setPlaceholderText("e.g. kitty, firefox, code (case-insensitive substring)")
        self.r_title = QLineEdit()
        self.r_title.setPlaceholderText("Optional window title filter")
        self.r_def_zone = QComboBox()
        self.r_start_float = QCheckBox("Start floating when opened")
        self.r_allow_edge = QCheckBox("Show & allow Floating → Edge Tiling")
        self.r_allow_tc = QCheckBox("Show & allow Tiled → Top-Center Float")

        for sig in (
            self.r_enabled.stateChanged,
            self.r_start_float.stateChanged,
            self.r_allow_edge.stateChanged,
            self.r_allow_tc.stateChanged,
        ):
            sig.connect(self._on_rule_fields_changed)
        for sig in (self.r_name.textChanged, self.r_class.textChanged, self.r_title.textChanged):
            sig.connect(self._on_rule_fields_changed)
        self.r_def_zone.currentIndexChanged.connect(self._on_rule_fields_changed)

        mf.addRow(self.r_enabled)
        mf.addRow("Rule Name:", self.r_name)
        mf.addRow("Match Class:", self.r_class)
        mf.addRow("Match Title:", self.r_title)
        mf.addRow("Default Open Zone:", self.r_def_zone)
        mf.addRow(self.r_start_float)
        mf.addRow(self.r_allow_edge)
        mf.addRow(self.r_allow_tc)
        rv.addWidget(match_grp)

        ov_grp = QGroupBox("Per-Edge Overrides for This App")
        ovf = QFormLayout(ov_grp)
        self.r_edge_overrides: dict[str, QComboBox] = {}
        for key, label in EDGE_KEYS:
            cb = QComboBox()
            cb.currentIndexChanged.connect(self._on_rule_fields_changed)
            self.r_edge_overrides[key] = cb
            ovf.addRow(f"{label}:", cb)
        rv.addWidget(ov_grp)
        rv.addStretch(1)

        scroll.setWidget(right_w)
        splitter.addWidget(scroll)
        splitter.setSizes([320, 640])
        return w

    def _refresh_all(self) -> None:
        self._loading_ui = True
        try:
            self.preset_combo.clear()
            for name in self.cfg["layouts"].keys():
                self.preset_combo.addItem(name)
            idx = self.preset_combo.findText(self.cfg["active_layout"])
            if idx >= 0:
                self.preset_combo.setCurrentIndex(idx)

            cur = self._current_layout_dict()
            use_hl_gaps = bool(self.cfg.get("use_hyprland_gaps", True))
            self.auto_activate_chk.setChecked(bool(self.cfg.get("auto_activate_layout", True)))
            self.use_hl_gaps_chk.setChecked(use_hl_gaps)
            self.gap_spin.setEnabled(not use_hl_gaps)
            self.gap_spin.setToolTip("Following Hyprland general:gaps_in / gaps_out" if use_hl_gaps else "Custom per-preset gap in pixels")
            self.gap_spin.setValue(int(cur.get("gap", 8)))
            self.stack_combo.setCurrentText(cur.get("stack_direction", "vertical"))
            self.layout_canvas.set_layout_data(cur["zones"], int(cur.get("gap", 8)))
            self.edge_zone_preview.set_layout_data(cur["zones"], int(cur.get("gap", 8)))
            self.edge_map.set_edges(self.cfg["edges"])

            self._refresh_zone_dropdowns()
            self._sync_zone_inspector(self.layout_canvas.selected_idx)
            self._sync_global_edge_settings()
            self._on_edge_selected(self.edge_map.selected_key)
            self._refresh_rule_list()
            self._refresh_hypr_layout_badge()
        finally:
            self._loading_ui = False

    def _refresh_zone_dropdowns(self) -> None:
        zones = self._current_layout_dict()["zones"]

        self.edge_zone_combo.clear()
        for i, z in enumerate(zones):
            self.edge_zone_combo.addItem(f"Zone {i}: {z.get('name', '')}", i)

        self.r_def_zone.clear()
        self.r_def_zone.addItem("Auto (Least Occupied Zone)", -1)
        for i, z in enumerate(zones):
            self.r_def_zone.addItem(f"Zone {i}: {z.get('name', '')}", i)

        for cb in self.r_edge_overrides.values():
            cb.clear()
            cb.addItem("Use Global Edge Setting", -1)
            cb.addItem("Disable Edge for This App", -2)
            for i, z in enumerate(zones):
                cb.addItem(f"Force Zone {i}: {z.get('name', '')}", i)

    def _sync_zone_inspector(self, idx: int) -> None:
        zones = self._current_layout_dict()["zones"]
        self._loading_ui = True
        try:
            if not (0 <= idx < len(zones)):
                self.z_name.setText("")
                return
            z = zones[idx]
            self.z_name.setText(z.get("name", ""))
            self.z_x.setValue(round(z["x"] * 100))
            self.z_y.setValue(round(z["y"] * 100))
            self.z_w.setValue(round(z["w"] * 100))
            self.z_h.setValue(round(z["h"] * 100))
        finally:
            self._loading_ui = False

    def _on_canvas_zones_changed(self) -> None:
        self._sync_zone_inspector(self.layout_canvas.selected_idx)
        self._loading_ui = True
        try:
            self._refresh_zone_dropdowns()
            self.edge_zone_preview.set_layout_data(self._current_layout_dict()["zones"], self.gap_spin.value())
            self._on_edge_selected(self.edge_map.selected_key)
        finally:
            self._loading_ui = False

    def _on_layout_opts_changed(self) -> None:
        if self._loading_ui:
            return
        self.cfg["auto_activate_layout"] = self.auto_activate_chk.isChecked()
        use_hl_gaps = self.use_hl_gaps_chk.isChecked()
        self.cfg["use_hyprland_gaps"] = use_hl_gaps
        self.gap_spin.setEnabled(not use_hl_gaps)
        self.gap_spin.setToolTip("Following Hyprland general:gaps_in / gaps_out" if use_hl_gaps else "Custom per-preset gap in pixels")
        cur = self._current_layout_dict()
        cur["gap"] = self.gap_spin.value()
        cur["stack_direction"] = self.stack_combo.currentText()
        self.layout_canvas.set_layout_data(cur["zones"], cur["gap"])
        self.edge_zone_preview.set_layout_data(cur["zones"], cur["gap"])

    def _refresh_hypr_layout_badge(self) -> None:
        ok, out = run_hyprctl(["getoption", "general:layout", "-j"])
        if ok:
            try:
                cur = json.loads(out).get("str", "?")
                if cur == "edgetile":
                    self.hl_layout_badge.setText("Hyprland: edgetile ✓")
                    self.hl_layout_badge.setStyleSheet("padding: 4px 8px; border-radius: 5px; background: #12261e; color: #7ee787; font-weight: bold;")
                else:
                    self.hl_layout_badge.setText(f"Hyprland: {cur}")
                    self.hl_layout_badge.setStyleSheet("padding: 4px 8px; border-radius: 5px; background: #2d1e12; color: #ffa657; font-weight: bold;")
                return
            except Exception:
                pass
        self.hl_layout_badge.setText("Hyprland: offline")
        self.hl_layout_badge.setStyleSheet("padding: 4px 8px; border-radius: 5px; background: #161b22; color: #8b949e;")

    def _on_zone_fields_changed(self) -> None:
        if self._loading_ui:
            return
        zones = self._current_layout_dict()["zones"]
        idx = self.layout_canvas.selected_idx
        if not (0 <= idx < len(zones)):
            return
        z = zones[idx]
        z["name"] = self.z_name.text()
        x = self.z_x.value() / 100.0
        y = self.z_y.value() / 100.0
        w = min(1.0 - x, self.z_w.value() / 100.0)
        h = min(1.0 - y, self.z_h.value() / 100.0)
        z["x"], z["y"], z["w"], z["h"] = round(x, 3), round(y, 3), round(max(0.1, w), 3), round(max(0.1, h), 3)
        self.layout_canvas.update()
        self.edge_zone_preview.update()
        self._loading_ui = True
        try:
            self._refresh_zone_dropdowns()
        finally:
            self._loading_ui = False

    def _reindex_zones(self, zones: list[dict[str, Any]]) -> None:
        for i, z in enumerate(zones):
            z["id"] = i

    def _split_selected_zone(self, horizontal: bool) -> None:
        zones = self._current_layout_dict()["zones"]
        idx = self.layout_canvas.selected_idx
        if not (0 <= idx < len(zones)):
            return
        z = zones[idx]
        if horizontal:
            half = round(z["h"] * 0.5, 3)
            if half < 0.1:
                return
            z["h"] = half
            nz = {"id": len(zones), "name": f"{z['name']} B", "x": z["x"], "y": round(z["y"] + half, 3), "w": z["w"], "h": half}
        else:
            half = round(z["w"] * 0.5, 3)
            if half < 0.1:
                return
            z["w"] = half
            nz = {"id": len(zones), "name": f"{z['name']} R", "x": round(z["x"] + half, 3), "y": z["y"], "w": half, "h": z["h"]}
        zones.insert(idx + 1, nz)
        self._reindex_zones(zones)
        self._refresh_all()

    def _add_zone(self) -> None:
        zones = self._current_layout_dict()["zones"]
        zones.append({"id": len(zones), "name": f"Zone {len(zones)}", "x": 0.25, "y": 0.25, "w": 0.5, "h": 0.5})
        self._reindex_zones(zones)
        self.layout_canvas.selected_idx = len(zones) - 1
        self._refresh_all()

    def _delete_selected_zone(self) -> None:
        zones = self._current_layout_dict()["zones"]
        if len(zones) <= 1:
            QMessageBox.information(self, "Zone Required", "A layout must keep at least 1 zone.")
            return
        idx = self.layout_canvas.selected_idx
        if 0 <= idx < len(zones):
            zones.pop(idx)
            self._reindex_zones(zones)
            self.layout_canvas.selected_idx = max(0, idx - 1)
            self._refresh_all()

    def _on_preset_selected(self, name: str) -> None:
        if self._loading_ui or not name or name not in self.cfg["layouts"]:
            return
        self.cfg["active_layout"] = name
        self._refresh_all()

    def _on_new_preset(self) -> None:
        name, ok = QInputDialog.getText(self, "New Layout Preset", "Preset name:")
        if not ok or not name.strip():
            return
        name = name.strip()
        if name in self.cfg["layouts"]:
            QMessageBox.warning(self, "Duplicate", f"Preset '{name}' already exists.")
            return
        self.cfg["layouts"][name] = copy.deepcopy(self._current_layout_dict())
        self.cfg["active_layout"] = name
        self._refresh_all()

    def _on_delete_preset(self) -> None:
        if len(self.cfg["layouts"]) <= 1:
            QMessageBox.information(self, "Cannot Delete", "At least one layout preset must remain.")
            return
        name = self.cfg["active_layout"]
        del self.cfg["layouts"][name]
        self.cfg["active_layout"] = next(iter(self.cfg["layouts"]))
        self._refresh_all()

    def _sync_global_edge_settings(self) -> None:
        es = self.cfg["edges"]
        prev = self.cfg["preview"]
        self.thresh_spin.setValue(int(round(es.get("threshold_px", 24))))
        self.corner_spin.setValue(int(round(es.get("corner_size_pct", 0.18) * 100)))
        self.tc_start_spin.setValue(int(round(es.get("top_center_start_pct", 0.30) * 100)))
        self.tc_end_spin.setValue(int(round(es.get("top_center_end_pct", 0.70) * 100)))
        self.round_spin.setValue(int(round(prev.get("rounding", 10))))

    def _on_global_edge_settings_changed(self) -> None:
        if self._loading_ui:
            return
        es = self.cfg["edges"]
        es["threshold_px"] = float(self.thresh_spin.value())
        es["corner_size_pct"] = round(self.corner_spin.value() / 100.0, 3)
        es["top_center_start_pct"] = round(min(self.tc_start_spin.value(), self.tc_end_spin.value() - 5) / 100.0, 3)
        es["top_center_end_pct"] = round(max(self.tc_end_spin.value(), self.tc_start_spin.value() + 5) / 100.0, 3)
        self.cfg["preview"]["rounding"] = float(self.round_spin.value())

    def _pick_color(self, key: str) -> None:
        cur = hex_to_qcolor(self.cfg["preview"].get(key, "#59a6ff47"), QColor(89, 166, 255, 71))
        col = QColorDialog.getColor(cur, self, f"Select {key}", QColorDialog.ColorDialogOption.ShowAlphaChannel)
        if col.isValid():
            self.cfg["preview"][key] = qcolor_to_hex(col)
            self.statusBar().showMessage(f"Updated {key}: {self.cfg['preview'][key]}")

    def _on_edge_selected(self, key: str) -> None:
        self._loading_ui = True
        try:
            is_tc = key == "top_center_float"
            self.edge_mode.setVisible(not is_tc)
            self.edge_zone_combo.setVisible(not is_tc)
            self.float_w_spin.setVisible(is_tc)
            self.float_h_spin.setVisible(is_tc)

            if is_tc:
                self.edge_sel_grp.setTitle("Tiled Drag → Top-Center Float")
                tc = self.cfg["edges"]["tiled_drag"]["top_center_float"]
                self.edge_enabled.setChecked(bool(tc.get("enabled", True)))
                self.float_w_spin.setValue(int(round(tc.get("float_w_pct", 0.60) * 100)))
                self.float_h_spin.setValue(int(round(tc.get("float_h_pct", 0.70) * 100)))
                self.edge_zone_preview.set_highlight(None)
            else:
                label = dict(EDGE_KEYS).get(key, key)
                self.edge_sel_grp.setTitle(f"Floating Drag → {label}")
                info = self.cfg["edges"]["floating_drag"][key]
                self.edge_enabled.setChecked(bool(info.get("enabled", True)))
                m_idx = self.edge_mode.findData(info.get("mode", "tile_zone"))
                self.edge_mode.setCurrentIndex(max(0, m_idx))
                z_idx = self.edge_zone_combo.findData(int(info.get("zone", 0)))
                self.edge_zone_combo.setCurrentIndex(max(0, z_idx))
                self.edge_zone_preview.set_highlight(info.get("zone", 0) if info.get("enabled") and info.get("mode") == "tile_zone" else None)
        finally:
            self._loading_ui = False

    def _on_edge_fields_changed(self) -> None:
        if self._loading_ui:
            return
        key = self.edge_map.selected_key
        if key == "top_center_float":
            tc = self.cfg["edges"]["tiled_drag"]["top_center_float"]
            tc["enabled"] = self.edge_enabled.isChecked()
            tc["float_w_pct"] = round(self.float_w_spin.value() / 100.0, 3)
            tc["float_h_pct"] = round(self.float_h_spin.value() / 100.0, 3)
            self.edge_zone_preview.set_highlight(None)
        else:
            info = self.cfg["edges"]["floating_drag"][key]
            info["enabled"] = self.edge_enabled.isChecked()
            info["mode"] = self.edge_mode.currentData()
            z_data = self.edge_zone_combo.currentData()
            if z_data is not None:
                info["zone"] = int(z_data)
            self.edge_zone_preview.set_highlight(info["zone"] if info["enabled"] and info["mode"] == "tile_zone" else None)
        self.edge_map.update()

    def _refresh_rule_list(self) -> None:
        cur_row = self.rule_list.currentRow()
        self.rule_list.clear()
        for r in self.cfg["app_rules"]:
            prefix = "✓" if r.get("enabled", True) else "○"
            cls = r.get("match_class") or r.get("match_title") or "(empty)"
            self.rule_list.addItem(f"{prefix} {r.get('name', 'Rule')} [{cls}]")
        if self.cfg["app_rules"]:
            self.rule_list.setCurrentRow(max(0, min(cur_row, len(self.cfg["app_rules"]) - 1)))
        else:
            self._sync_rule_editor(-1)

    def _sync_rule_editor(self, row: int) -> None:
        self._loading_ui = True
        try:
            rules = self.cfg["app_rules"]
            valid = 0 <= row < len(rules)
            for w in (self.r_enabled, self.r_name, self.r_class, self.r_title, self.r_def_zone, self.r_start_float, self.r_allow_edge, self.r_allow_tc):
                w.setEnabled(valid)
            for cb in self.r_edge_overrides.values():
                cb.setEnabled(valid)
            if not valid:
                return

            r = rules[row]
            self.r_enabled.setChecked(bool(r.get("enabled", True)))
            self.r_name.setText(r.get("name", "Rule"))
            self.r_class.setText(r.get("match_class", ""))
            self.r_title.setText(r.get("match_title", ""))
            dz_idx = self.r_def_zone.findData(int(r.get("default_zone", -1)))
            self.r_def_zone.setCurrentIndex(max(0, dz_idx))
            self.r_start_float.setChecked(bool(r.get("start_floating", False)))
            self.r_allow_edge.setChecked(bool(r.get("allow_edge_tile", True)))
            self.r_allow_tc.setChecked(bool(r.get("allow_top_center_float", True)))

            ov = r.get("edge_zone_overrides", {})
            for key, cb in self.r_edge_overrides.items():
                val = int(ov.get(key, -1))
                idx = cb.findData(val)
                cb.setCurrentIndex(max(0, idx))
        finally:
            self._loading_ui = False

    def _on_rule_fields_changed(self) -> None:
        if self._loading_ui:
            return
        row = self.rule_list.currentRow()
        if not (0 <= row < len(self.cfg["app_rules"])):
            return
        r = self.cfg["app_rules"][row]
        r["enabled"] = self.r_enabled.isChecked()
        r["name"] = self.r_name.text()
        r["match_class"] = self.r_class.text()
        r["match_title"] = self.r_title.text()
        r["default_zone"] = int(self.r_def_zone.currentData())
        r["start_floating"] = self.r_start_float.isChecked()
        r["allow_edge_tile"] = self.r_allow_edge.isChecked()
        r["allow_top_center_float"] = self.r_allow_tc.isChecked()

        overrides: dict[str, int] = {}
        for key, cb in self.r_edge_overrides.items():
            val = int(cb.currentData())
            if val != -1:
                overrides[key] = val
        r["edge_zone_overrides"] = overrides

        item = self.rule_list.item(row)
        if item:
            prefix = "✓" if r["enabled"] else "○"
            cls = r["match_class"] or r["match_title"] or "(empty)"
            item.setText(f"{prefix} {r['name']} [{cls}]")

    def _add_app_rule(self, match_class: str = "", match_title: str = "") -> None:
        rule = {
            "enabled": True,
            "name": match_class or "New App Rule",
            "match_class": match_class,
            "match_title": match_title,
            "default_zone": -1,
            "start_floating": False,
            "allow_edge_tile": True,
            "allow_top_center_float": True,
            "edge_zone_overrides": {},
        }
        self.cfg["app_rules"].append(rule)
        self._refresh_rule_list()
        self.rule_list.setCurrentRow(len(self.cfg["app_rules"]) - 1)

    def _pick_running_app(self) -> None:
        dlg = RunningAppsDialog(self)
        if dlg.exec() == QDialog.DialogCode.Accepted and (dlg.selected_class or dlg.selected_title):
            self._add_app_rule(dlg.selected_class, "")

    def _delete_app_rule(self) -> None:
        row = self.rule_list.currentRow()
        if 0 <= row < len(self.cfg["app_rules"]):
            self.cfg["app_rules"].pop(row)
            self._refresh_rule_list()

    def _on_reload_disk(self) -> None:
        self.cfg = self._load_config()
        self._refresh_all()
        self.statusBar().showMessage(f"Reloaded {config_path()}")

    def _on_activate_layout(self) -> None:
        ok, out = run_hyprctl(["edgetile", "activate"])
        if not ok:
            ok, out = run_hyprctl(["keyword", "general:layout", "edgetile"])
        self._refresh_hypr_layout_badge()
        if ok:
            self.statusBar().showMessage("Activated edgetile layout in Hyprland")
        else:
            QMessageBox.warning(self, "Hyprctl Error", f"Could not set layout:\n{out}")

    def _save_config(self, apply_live: bool) -> None:
        p = config_path()
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(json.dumps(self.cfg, indent=2) + "\n")
        if not apply_live:
            self.statusBar().showMessage(f"Saved {p}")
            return
        ok, out = run_hyprctl(["edgetile", "reload"])
        self._refresh_hypr_layout_badge()
        if ok:
            self.statusBar().showMessage(f"Saved & applied live ({out})")
        else:
            self.statusBar().showMessage(f"Saved {p} (hyprctl edgetile reload: {out})")


def main() -> int:
    app = QApplication(sys.argv)
    win = EdgeTileSettingsWindow()
    win.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
