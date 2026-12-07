# Material Function Library（虚幻引擎材质函数库插件）

一个**引擎级**的材质函数库 + 关卡编辑器工具栏面板。

- 装一次，所有项目都能用（不需要每个项目复制）
- 工具栏小图标 → 打开面板 → 把材质函数直接拖进内容浏览器
- 库里的原件永远不会被移动或修改
- 支持多选拖拽、删除、把项目里的函数加入库

![UE](https://img.shields.io/badge/Unreal%20Engine-5.8.4-0E1128)
![License](https://img.shields.io/badge/License-MIT-green)

---

## 一、版本要求（重要）

| 项目 | 要求 |
|---|---|
| 引擎 | **Unreal Engine 5.8.4（Epic Games Launcher 安装版，Windows）** |
| 实测版本 | `5.8.4-58902052+++UE5+Release-5.8` |
| 其他版本 | UE 5.7 / 5.9 / 源码构建引擎的 DLL 不兼容，需要用 `Source/` 重新编译（见下文） |

> 为什么限定版本：界面插件是预编译的编辑器 DLL，必须和引擎二进制版本一致才能加载。

---

## 二、安装（3 步）

1. 关闭虚幻编辑器；
2. 下载本仓库（Code → Download ZIP）或 Release 里的压缩包，解压；
3. 把 `Engine` 文件夹整体覆盖到你的引擎安装目录，例如：

   ```
   D:\UnrealEngine\UE_5.8\
   ```

   覆盖后应存在：

   ```
   D:\UnrealEngine\UE_5.8\Engine\Plugins\MaterialFunctionLibrary\
   D:\UnrealEngine\UE_5.8\Engine\Plugins\MaterialFunctionLibraryUI\
   ```

4. 重新打开**任意项目**（新建的空项目也可以），无需其它配置。

**验证安装成功**：关卡编辑器工具栏出现一个**无文字的小图标**（位置在「开始模拟 / 停止」按钮右侧），点击后弹出 `Material Function Library` 面板，标题显示 `43 material functions in the library`。

> 也可以不用图标：控制台执行 `MFLL.OpenLibrary` 打开面板。

---

## 三、使用方法

### 1. 打开面板

工具栏小图标，或控制台执行 `MFLL.OpenLibrary`。面板会**固定在编辑器上层**：点视口、内容浏览器或其它面板都不会把它盖住，随编辑器一起最小化；重复点图标只会把已有面板提到最前，不会重复开窗。

> 库由所有项目共享：其他项目往库里新增/修改了函数，点一次 **Refresh** 就能看到，不需要重启编辑器。
> 面板列表直接读取插件目录里的文件（每个项目都一样），不会再出现"A 项目有、B 项目没有"。

### 2. 把材质函数拖到项目里（复制，不移动原件）

1. 在内容浏览器里**先进入目标文件夹**（双击进入，例如 `/Game/Materials`）；
2. 在面板里点选一行；按住 `Ctrl` 可以**多选**；
3. 拖到内容浏览器的**空白处**松开；
4. 右上角提示 `Copied N material function(s) to /Game/...`，资产就出现在当前文件夹里。

> ⚠️ 请拖到**空白区域**，不要拖到文件夹图标上——文件夹图标会拦截拖放事件。
>
> 如果这个函数内部还调用了别的材质函数，那些被调用的函数会**一起复制**过来，并把调用关系改指向新副本，不会出现 `Unspecified Function`。

### 3. 编辑材质函数

双击面板里的行，或双击内容浏览器里的资产，即可打开材质函数编辑器。

### 4. 把项目里的材质函数加入库

在内容浏览器里把材质函数**拖到面板上**：会复制一份到
`/MaterialFunctionLibrary/Functions/Imported`，项目里的原资产保留。

### 5. 删除库里的材质函数

每行右侧的 **Remove** 按钮 → 确认。
⚠️ 删除会从插件内容中移除，**所有项目生效且不可撤销**。

### 6. 刷新列表

面板右上角 **Refresh**。

---

## 四、仓库结构

```
Engine/Plugins/MaterialFunctionLibrary/     材质函数内容（43 个 MF + 纹理/RVT 依赖，共 64 个资产）
Engine/Plugins/MaterialFunctionLibraryUI/   工具栏图标 + 面板（预编译 DLL）
Source/MaterialFunctionLibraryUI/           界面插件 C++ 源码
```

材质函数路径：`/MaterialFunctionLibrary/Functions/...`

---

## 五、常见问题

**Q：工具栏没有图标？**
- 编辑 → 插件，确认两个插件已启用（默认启用）；
- 重启编辑器；
- 日志里搜索 `[MaterialFunctionLibraryUI] Module started`。若出现
  `Failed to load ... MaterialFunctionLibraryUI.dll`，说明引擎版本不匹配（见下一节）。

**Q：拖拽没反应？**
- 必须拖到内容浏览器**空白处**松开，不能拖到文件夹图标上；
- 目标必须是项目内容（`/Game` 下），拖到引擎内容目录不会复制。

**Q：材质函数里缺纹理？**
- 本仓库已包含全部依赖，正常不会缺；如果替换过内容，请用仓库原始文件恢复。

---

## 六、其他引擎版本 / 自行编译

引擎是 **5.8.4 Launcher 安装版**时才能直接加载本 DLL。其它情况：

1. 把 `Source/MaterialFunctionLibraryUI` 作为**项目级插件**编译
   （Installed 安装版引擎不能直接编译引擎级插件）；
2. 在项目里建 `Plugins/MaterialFunctionLibraryUI/`，放入 `Source/`、`Resources/Icon128.png`
   和 `MaterialFunctionLibraryUI.uplugin`（可从 `Engine/Plugins/MaterialFunctionLibraryUI` 复制）；
3. 用该项目的 `UnrealBuildTool` 编译一次即可。

材质函数内容（`MaterialFunctionLibrary` 插件）与引擎版本基本无关，可直接使用。

---

## License

MIT（见 [LICENSE](LICENSE)）
