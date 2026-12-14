# Drawing Tools for GD

Draw straight into the level editor, or turn a GIF frame into polygon objects.

## Build tab

The tool lives in a **Drawing Tools** tab in the editor's Build tab bar:

- **Brush** - drag to paint a thick freehand stroke.
- **Polygon** - click points, then click the first point, press `Enter`, or hit
  **Finish** to fill the shape.
- **GIF** - pick a `.gif`, choose a frame in the preview, and import it at the
  centre of the current view. **Cutout** removes the background and keeps the
  largest subject. Colours are reduced to a compact palette and baked as
  overlapping fills, with round blobs as circles and dark line art as smoothed
  black strokes. **Outline Subject** is an optional extra bold border.
- **Settings** - brush width, colour channel, import width/detail, colour count,
  simplification, seam overlap, shape fitting, and background/alpha masking.

Hold `Alt` while drawing to snap to the 30-unit grid. Hold `Shift` to align to
the previous point.

All strokes, fills, and imports are added as one undo step and the new objects
are selected afterwards.

Inspired by [Allium](https://github.com/altalk23/Allium).
