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

## Requirements & portability

| Item | Detail |
|---|---|
| Engine version | **Unreal Engine 5.8.4** (Installed / Launcher build). The UI plugin is a **precompiled Win64 DLL**, so no project C++ compilation is needed. |
| Platform | Windows x64 only (the shipped binary). The source in `Source/` can be rebuilt for other platforms/engines. |
| Installation scope | **Engine-level.** Both plugins are copied to `<UE_5.8>\Engine\Plugins\`. Put them in a project's `Plugins/` folder instead and the library becomes project-local (only that project sees it). |
| Write permission | The engine `Engine\Plugins` folder must be writable — the panel copies and deletes real `.uasset` files there. Locked/read-only engine installs (some studio setups) need an admin copy step. |
| Version binding | Baking the plugin into a different engine version requires rebuilding the module (`Build.cs` provided); the precompiled DLL is version-specific. A version mismatch shows up as the module failing to load. |
| Multiple editors | Several editors can use the same library at once. The panel watches the folder and refreshes within ~2 s. Deleting an asset that another editor currently has loaded may be refused by Windows; the panel reports it — close that editor and retry. |
| Project packaging | The library content lives in an engine plugin. As with any engine plugin asset referenced by a project material, it must be cooked for packaged builds; unreferenced library functions are not cooked. |

## Why a panel at all?

Unreal already has a **Material Function Library palette** inside the Material Editor: it lists
loaded functions and functions found through the Content Browser database
([official docs](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-material-functions-overview?application_version=5.3)).
So "a function is visible in the palette" is a built-in engine feature — this plugin does not replace
it, it adds the *management* layer the palette does not provide.

| Capability | Built-in palette | This plugin |
|---|---|---|
| Function visible across projects | Yes, if the asset lives in shared/engine content | Yes — engine plugin content |
| Collect functions from a project into a shared library | Manual copy / Migrate, create a content plugin by hand | Select in Content Browser → **Add Selected**, or drag onto the panel |
| Pull a function back into a project | Manual copy / Migrate | Drag a row into a Content Browser folder |
| Nested function handling | None — a missing call target becomes *Unspecified Function* | Every add asks about missing dependencies; delete cleans up unused ones |
| Name collisions | Manual rename | Same name is replaced / reused, no `_1`, `_2` copies |
| Cross-editor consistency | None | Panel auto-refreshes within ~2 s |

## Installation

1. Copy `Engine/Plugins/MaterialFunctionLibrary` and `Engine/Plugins/MaterialFunctionLibraryUI`
   into your engine's `Engine/Plugins` folder: `<UE_5.8>\Engine\Plugins\`.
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
* When a function calls other material functions, the panel **always** asks, listing the two groups:
  *dependencies that are missing and will be copied together*, and *dependencies already in the
  library (skipped)*. The question is repeated every time, so it does not disappear after the first
  import.
* Copying out to a folder that already has the same function **replaces** it instead of creating a
  suffixed copy, and the new asset shows up in the Content Browser immediately (the panel triggers an
  asset-registry rescan).
* Removing a row deletes the real `.uasset` from the plugin folder, removes dependencies it brought
  in that nothing else references, and refreshes the Content Browser. If another editor has the file
  open, the panel reports it — close that editor and retry.

## Known limitations / roadmap

* Deletion is global and not routed through the editor undo stack — a trash folder (recoverable
  delete) is the next planned improvement.
* No categories, search, thumbnails or favourites yet; the list is sorted by asset name.
* No author/version/changelog metadata on library entries, and no manifest for version control.
* Cross-project reference checks only see the currently running editor's asset registry; a project
  that is not open is not analysed.
* Precompiled binary is Windows x64 / UE 5.8.4 only.

## 中文速览

* **定位**：官方材质编辑器里的"材质函数库"调色板只是"显示"；本插件补的是"管理"——把项目里的函数收进引擎级共享库、从库里拖回项目、处理连带函数、避免重名副本。
* **可移植性**：插件放在引擎 `Engine\Plugins` 下，所以对使用同一引擎构建的所有项目生效；放到某个项目的 `Plugins` 下就只对该项目生效。
* **环境要求**：UE 5.8.4、Windows x64、引擎目录可写；换引擎版本需要重新编译模块（源码已附）。
* **注意**：删除是全局且不可撤销的（后续计划加回收站）；跨项目引用检查只覆盖当前打开的项目。

## Support / 赞助

If this plugin saves you time, you can buy me a coffee via Alipay (scan the QR code):

如果这个插件帮到了你，欢迎用支付宝扫码支持一下（打开支付宝 → 扫一扫）：

<img src="Docs/Sponsor/Alipay-QR.jpg" alt="Alipay sponsor QR code" width="280">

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
