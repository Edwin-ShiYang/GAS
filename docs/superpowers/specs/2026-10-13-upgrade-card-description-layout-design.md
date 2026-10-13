# Upgrade Card Description Layout Design

## Goal

Display upgrade descriptions of varying length without requiring manually shortened copy, while keeping the body text readable.

## Design

- Wrap descriptions automatically at word boundaries using the current description box width.
- Keep a fixed readable font size and aspect ratio; do not use `SHRINK_TO_FIT`.
- Preserve explicit newline characters as intentional paragraph or line breaks.
- Compute the wrapped line count before drawing.
- Expand the description region upward when additional lines are required, without overlapping the ability title or icon.
- If the complete card content becomes taller than the available screen, the selection panel must provide vertical scrolling rather than truncating the description.
- Do not use ellipses; the complete description remains available.

## Components

- `WrapTextToWidth`: converts source text into wrapped lines using `BitmapFont::GetTextWidth`.
- `UpgradeCard::Render`: calculates the available description width, wraps the text, calculates the required description height, and draws the complete wrapped result.
- `UpgradeSelectionPanel`: owns overflow behavior when card height exceeds the available screen.

## Edge Cases

- A single word wider than the description region is placed on its own line.
- Existing `\n` characters start a new line and are not discarded.
- Empty descriptions render no text.
- Text is never silently truncated or reduced below the selected readable size.

## Verification

- Verify short, two-line, four-line, and paragraph-length descriptions.
- Verify explicit `\n` and automatic wrapping can coexist.
- Verify text stays inside its own card and does not overlap the title, icon, or neighboring cards.
