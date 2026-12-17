# Harpy Editor+

A Geode mod for Geometry Dash's level editor that adds drawing tools, custom object brushes, Google Fonts text baking, and image/GIF-to-triangles importing inside a Build tab.

> Inspired by [Allium](https://github.com/altalk23/Allium) by alk.

## Features

- **Drawing Tools**: Freehand **Brush**, **Line**, smooth **Curve**, **Lasso** fill, **Polygon** fill, **Ellipse / Circle**, **Paint Bucket**, **Eraser**, **Eyedropper**, and **Mirror** symmetry (`Alt` = grid snap, `Shift` = axis/circle snap).
- **Paint Bucket**: Click inside an empty area enclosed by strokes or objects to fill it with the current colour channel as new fill objects (one undo step).
- **Magic Select**: Click an object to select it and every touching object with the same colour, or drag a loop to select all objects whose centres lie inside it.
- **Stroke Stabilizer**: Smooths freehand **Brush**, **Lasso**, and **Custom Brush** strokes; toggle it from the toolbar and tune its strength in Settings.
- **Text to Polygons**: Search and download fonts directly from Google Fonts, preview the selected font, and bake text into grouped GD triangles.
- **Custom Object Brush**: Choose a Geometry Dash object ID, spacing, scale, and angle behavior, then stamp it along a stroke.
- **Image Importer**: Import PNG, JPEG, BMP, SVG, and animated GIFs with **Cutout** background removal, an interactive **Edit Mask** (Magic Wand) editor, live **Tolerance** adjustment, up to 60 animation frames, and configurable object limits.

## Requirements

- [Geode](https://geode-sdk.org/) `6.0.0` (GD `2.2091`)
- [Editor Tab API](https://github.com/Alphalaneous/EditorTab-API) `>= 3.0.0`

## Building

```sh
geode build
```

Or with CMake:

```sh
cmake --build build
```

## Credits & Licences

- **Mod code**: MIT ([LICENSE](LICENSE))
- **Object baking math**: Adapted from [Allium](https://github.com/altalk23/Allium) (Boost Software License 1.0)
- **Libraries**: `stb_image.h` & `stb_truetype.h` (public domain / MIT), `earcut.hpp` (ISC)
- **Icons**: [Google Material Symbols](https://fonts.google.com/icons) (Apache 2.0)
