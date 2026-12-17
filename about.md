# Drawing Tools for GD

Draw straight into the level editor, stamp custom objects, or turn images into polygon objects.

## Build tab

The tool lives in a **Drawing Tools** tab in the editor's Build tab bar:

- **Brush** - drag to paint a thick freehand stroke.
- **Custom Brush** - enter a Geometry Dash object ID and stamp it along a stroke with adjustable spacing, scale, and angle.
- **Paint Bucket** - click inside an empty area enclosed by strokes or level objects to fill it with the current colour channel. You can increase **Object Limit** in Settings if a large fill needs more objects.
- **Magic Select** - click an object to select it plus every touching object with a matching colour (tolerance is adjustable in Settings), or drag a loop around objects to select everything whose centre is inside the loop.
- **Stabilizer** - smooths freehand Brush, Lasso, and Custom Brush strokes. Toggle it with the Stabilizer button and set **Stroke Stabilizer** strength in Settings.
- **Polygon** - click points, then click the first point, press `Enter`, or hit
  **Finish** to fill the shape.
- **Image** - pick a PNG, JPEG, BMP, SVG, or GIF, choose a frame (for GIF) in the preview, and import it at the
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
