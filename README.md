# Material Function Library (Unreal Engine 5.8)

An **engine-level material function library** plus an editor panel that lets you browse the library
and move functions in and out of it from any project.

* `Engine/Plugins/MaterialFunctionLibrary` — content-only plugin holding the library
  (`Content/Functions`, 43 material functions / textures).
* `Engine/Plugins/MaterialFunctionLibraryUI` — editor plugin with the precompiled panel
  (toolbar button, Tools menu entry, console command `MFLL.OpenLibrary`).

Because both plugins live in `Engine/Plugins`, **every project that uses this engine build sees the
same library** — functions added from project A are available in project B, without copying the
plugin into each project.

## Requirements

* Unreal Engine 5.8.4 (Installed / Launcher build) — the editor plugin ships as a precompiled DLL,
  so no project-level C++ compilation is required.
* Windows x64.

## Installation

1. Copy `Engine/Plugins/MaterialFunctionLibrary` and `Engine/Plugins/MaterialFunctionLibraryUI`
   into your engine's `Engine/Plugins` folder:
   `<UE_5.8>\Engine\Plugins\`.
2. Restart the editor.
3. Open the panel with any of:
   * the toolbar icon,
   * **Tools → Material Function Library**,
   * the console command `MFLL.OpenLibrary`.

The panel is a normal editor tab (dock it with *Dock in layout* if you want it permanently placed);
it never floats above the Content Browser.

## Using the panel

| Action | How |
|---|---|
| Add functions to the library | Select material functions in the Content Browser → **Add Selected** |
| Add by drag & drop | Drag material functions from the Content Browser **onto the panel** |
| Copy out to a project | Drag one or more rows from the panel **into a Content Browser folder** |
| Remove from the library | Click **Remove** on a row (deletes the asset from the plugin folder) |
| Refresh | Automatic (the panel watches the library folder), or press **Refresh** |

Notes:

* Adding a function that is already in the library **reuses** the existing entry — no `_1`, `_2`
  duplicates are created. Leftover numeric-suffix copies of the same function are cleaned up.
* When a function calls other material functions that the library does not contain yet, the panel
  asks whether to add those dependencies too (for drag-in and drag-out). The question is repeated
  every time, because removing a function also removes the dependencies it brought in that nothing
  else uses.
* Copying out to a folder that already has the same function **replaces** it instead of creating a
  suffixed copy, and the new asset shows up in the Content Browser immediately.
* Removing a row deletes the real `.uasset` from the plugin folder (and refreshes the Content
  Browser). If another editor has the file open, the panel reports it — close that editor and retry.

## Project layout

```
Engine/Plugins/MaterialFunctionLibrary/        content-only library plugin
Engine/Plugins/MaterialFunctionLibraryUI/      editor UI plugin (precompiled Win64 DLL)
Source/MaterialFunctionLibraryUI/              source of the editor UI plugin
  Private/MaterialFunctionLibraryUIModule.*      panel tab + toolbar/menu registration + drag-out
  Private/SMaterialFunctionLibraryPanel.*        the panel widget (list, add, remove, prompts)
  Private/MaterialFunctionLibraryDependencies.*  copy/delete with dependency handling
  Private/MaterialFunctionLibraryDragDropOp.*    drag payload carrying library rows
```

## License

MIT — see `LICENSE`.
