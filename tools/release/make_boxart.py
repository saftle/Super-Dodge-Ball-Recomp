#!/usr/bin/env python3
"""Compose the launcher's hero art (the panel on the left of the game card).

The launcher draws assets/img/boxart.tga in a portrait slot, and draws a
generic cartridge placeholder when there is none. This builds ours from the
project's own material: a screenshot of the recompilation and the title set
in the launcher's own font.

Why we draw one instead of using the retail box front: the retail cover
carries the Nintendo Seal of Quality and the line "Licensed by Nintendo for
Play on The Nintendo Entertainment System". This program is not licensed by
Nintendo and says so in its README, so that image in this launcher would
assert something false. The artwork is also CSG Imagesoft's. The reference
recompilation (Super Mario Bros.) draws its own box front too.

Usage:

    # USA release art (default)
    python3 tools/release/make_boxart.py
    # Japanese release art
    python3 tools/release/make_boxart.py \
        --title "NEKKETSU KOUKOU" --subtitle "DODGEBALL-BU" \
        --out docs/assets/boxart-jp.tga
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
FONT_BOLD = ROOT / "external/recomp-ui/assets/common/fonts/LatoLatin-Bold.ttf"
FONT_REGULAR = ROOT / "external/recomp-ui/assets/common/fonts/LatoLatin-Regular.ttf"
# CJK-capable font: Noto Sans CJK JP (Bold), fallback to system sans if not
# found. Used for Japanese titles on the JP box art.
FONT_CJK = Path("/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc")
FONT_CJK_FALLBACK = Path("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")

W, H = 300, 434          # the reference box front's proportions
MARGIN = 14


def has_cjk(text):
    return any(ord(c) >= 0x1100 for c in text)


def get_font_path(text):
    """Pick a font that can render the text: CJK if needed, Lato otherwise."""
    if has_cjk(text):
        if FONT_CJK.is_file():
            return FONT_CJK
        if FONT_CJK_FALLBACK.is_file():
            return FONT_CJK_FALLBACK
    return FONT_BOLD


def fit_font(draw, text, font_path, max_size, min_size, max_width):
    """Return the largest font size at which text fits within max_width."""
    size = max_size
    while size >= min_size:
        font = ImageFont.truetype(str(font_path), size)
        box = draw.textbbox((0, 0), text, font=font)
        if box[2] - box[0] <= max_width:
            return font
        size -= 1
    return ImageFont.truetype(str(font_path), min_size)


def centred(draw, text, font, y, fill, width=W):
    box = draw.textbbox((0, 0), text, font=font)
    draw.text(((width - (box[2] - box[0])) // 2, y), text, font=font, fill=fill)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Compose the launcher's hero box-art panel."
    )
    parser.add_argument("--screenshot", default=ROOT / "docs/assets/title.png",
                        type=Path, help="in-game screenshot for the centre panel")
    parser.add_argument("--title", default="SUPER",
                        help="first title line")
    parser.add_argument("--subtitle", default="DODGE BALL",
                        help="second title line")
    parser.add_argument("--tag", default="RECOMPILATION",
                        help="small tag line under the title")
    parser.add_argument("--console", default="NES",
                        help="console name for the footer (NES or FAMICOM)")
    parser.add_argument("--out", default=ROOT / "docs/assets/boxart.tga",
                        type=Path, help="output .tga path")
    args = parser.parse_args()

    if not args.screenshot.is_file():
        print(f"missing {args.screenshot}", file=sys.stderr)
        return 2
    if not FONT_BOLD.is_file():
        print(f"missing {FONT_BOLD}", file=sys.stderr)
        return 2
    font_for = get_font_path(args.title)
    if has_cjk(args.title) and not font_for.is_file():
        print(f"no CJK font: looked for {FONT_CJK} and {FONT_CJK_FALLBACK}",
              file=sys.stderr)
        return 2

    art = Image.new("RGB", (W, H), (14, 14, 20))
    draw = ImageDraw.Draw(art)

    content_w = W - MARGIN * 2

    title_path = get_font_path(args.title)
    subtitle_path = get_font_path(args.subtitle)
    title_font = fit_font(draw, args.title, title_path, 27, 16, content_w)
    subtitle_font = fit_font(draw, args.subtitle, subtitle_path, 27, 16, content_w)
    tag_font = ImageFont.truetype(str(get_font_path(args.tag)), 11)

    # --- title ------------------------------------------------------------
    centred(draw, args.title, title_font, 16, (238, 238, 244))
    centred(draw, args.subtitle, subtitle_font, 44, (226, 62, 62))
    centred(draw, args.tag, tag_font, 78, (150, 150, 165))

    # --- the screenshot ---------------------------------------------------
    shot = Image.open(args.screenshot).convert("RGB")
    frame_h = H - 78 - 46 - MARGIN * 2
    ratio = frame_h / shot.size[1]
    shot = shot.resize((int(shot.size[0] * ratio), frame_h), Image.LANCZOS)
    if shot.size[0] > content_w:
        crop = (shot.size[0] - content_w) // 2
        shot = shot.crop((crop, 0, crop + content_w, frame_h))
    x = (W - shot.size[0]) // 2
    y = 78 + MARGIN
    art.paste(shot, (x, y))
    draw.rectangle([x - 1, y - 1, x + shot.size[0], y + shot.size[1]],
                    outline=(64, 64, 76), width=1)

    # --- footer -----------------------------------------------------------
    centred(draw, f"{args.console}  ·  CYCLE-ACCURATE", tag_font, H - 32, (120, 120, 135))
    centred(draw, "2026", tag_font, H - 18, (90, 90, 104))

    args.out.parent.mkdir(parents=True, exist_ok=True)
    art.save(args.out, format="TGA", compression="tga_rle")
    print(f"wrote {args.out} ({art.size[0]}x{art.size[1]})")
    art.save("/tmp/opencode/boxart_preview.png")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
