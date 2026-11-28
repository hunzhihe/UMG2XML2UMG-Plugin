# UMG2XML2UMG

把 Widget Blueprint 导出成 XML DSL，再烘焙回 Widget Blueprint，**全程只使用引擎原生的 UMG 控件类**。

```
WBP  ──Export──▶  XML DSL  ──Bake──▶  WBP
         ▲                              │
         └──────── 同一张 tag 表 ────────┘
```

## 为什么要单独做一个插件

常见的 XML → UMG 工具会把 tag 映射到插件自己声明的 `UWidget` 子类（例如 `UXmlTextBlock`），以便挂一些引擎没有的扩展属性。代价是：任何 `WBP → XML → WBP` 的往返都会把控件父类换成插件的类，C++ 侧 `BindWidget` 也必须跟着改用插件类型，蓝图从此离不开这个插件。

UMG2XML2UMG 的约束是反过来的：

- **插件不声明任何 `UWidget` 子类。** Runtime 模块只有一个 `UUmgXmlSettings`。
- tag ↔ 引擎类只有一张表（`FXmlTagRegistry`），构建和导出都读它，两个方向不可能不一致。
- 解析不到 tag 时**直接报错**，绝不静默回退到私有类。
- 无法落在原生属性上的写法由 `Class="..."` 显式表达，往返即保持原类。

因此产物是一棵纯原生 UMG 控件树：`UTextBlock` 永远是 `UTextBlock`，`UVerticalBox` 永远是 `UVerticalBox`。

## 已验证的往返

`Docs/Examples/RoundTripSample.xml` 覆盖了面板、槽位、文本、按钮、进度条、Spacer、SizeBox、Border 九类节点：

1. Bake → WBP
2. Export → `A1.xml`
3. Bake `A1.xml` → 第二个 WBP
4. Export → `B1.xml`

结果：`A1.xml` 与 `B1.xml` **逐字节相同**，且导出的 DSL 中 **`Class` 属性数量为 0** —— 说明每个控件都是 tag 表里的精确原生类，没有任何一把"父类被替换"。

## 安装

插件放在 `<Project>/Plugins/UMG2XML2UMG`，重新生成工程文件并编译 Editor target。插件不包含 Content，也不需要额外依赖。

## 用法

菜单：`Level Editor → UMG2XML2UMG`

- **烘焙 DSL 为控件蓝图**：选一个 `.xml`，生成到 `BakedBlueprintOutputPath`（默认 `/Game/UI`），资产名 `WBP_<文件名>`。目标已存在时直接失败，不会覆盖。
- **增量重烘焙到已有控件蓝图**：同一路径重建；资产不存在时等价于 Bake。这是日常迭代入口。
- **从 DSL 生成 C++ 绑定头文件**：选一个 `.xml`，同目录生成 `<文件名>_Bindings.h`。
- **导出控件蓝图为 DSL**：选一个 `.uasset`，同目录生成同名 `.xml`。

控制台（适合批处理 / 自动化验证）：

```
UMG2XML2UMG.Bake   <DslFile> [AssetPath]     # 只新建，目标存在则失败
UMG2XML2UMG.Rebake <DslFile> [AssetPath]     # 增量重建
UMG2XML2UMG.GenerateHeader <DslFile> [OutFile]   # 生成 BindWidget 声明
UMG2XML2UMG.Export <AssetPath> <OutFile>
```

Headless 往返自检：

```
UnrealEditor-Cmd.exe <Project>.uproject -unattended -nullrhi ^
  -ExecCmds="UMG2XML2UMG.Bake D:/tmp/A.xml /Game/UI/T/U2X_A,UMG2XML2UMG.Export /Game/UI/T/U2X_A D:/tmp/A1.xml,UMG2XML2UMG.Bake D:/tmp/A1.xml /Game/UI/T/U2X_B,UMG2XML2UMG.Export /Game/UI/T/U2X_B D:/tmp/B1.xml,QUIT_EDITOR"
```

注意 `-ExecCmds` 用**逗号**分隔多条命令。

## 增量重烘

Rebake 不删除资产再重建，而是在原资产上原地重建控件树，因此：

- 资产 GUID 与引用关系不变（其他 WBP、C++ 属性指向它的引用都还成立）。
- **同名同类的控件复用同一个对象**，蓝图中指向该控件的事件绑定和节点引用不会断。
- 复用前控件属性会被重置为类默认值（保留 `bIsVariable`），所以 DSL 里删掉的属性不会残留在 WBP 上 —— DSL 始终是唯一真相。
- 每次重烘都会打印统计：`reused / created / discarded`，可以直接看出这次改动影响面。

失败保护有三层，确保坏 DSL 不会破坏资产：

1. 先解析所有节点的类（未知 tag、类加载失败会在这里停下）；
2. 再把整棵树构建到一个临时 WidgetTree 里试跑（叶子挂子节点之类的结构错误在这里停下）；
3. 真正改动资产时包在编辑器事务里，编译失败则不保存并提示 Ctrl+Z。

实测：把 DSL 从 `Title/Left/Right` 改成 `Title(改字号)/Center/Right`，统计为 `reused 4, created 1, discarded 1`；随后用一份含非法 tag 的 DSL 重烘，资产内容与改动前逐字节一致。

完整流程、复用判定规则与失败处理见 [`Docs/incremental-rebake.md`](Docs/incremental-rebake.md)。

## 配置

`Project Settings → Plugins → UMG2XML2UMG`（或 `Config/DefaultUMG2XML2UMG.ini`）：

| 配置项（界面显示名） | 默认 | 说明 |
|---|---|---|
| `BaseWidgetClass`（控件蓝图基类） | `/Script/UMG.UserWidget` | 烘焙出的 WBP 的父类。保持 `UUserWidget`；DSL 根节点也可用 `ParentClass="..."` 覆盖 |
| `BakedBlueprintOutputPath`（烘焙输出目录） | `/Game/UI` | 烘焙输出目录 |
| `DslRootPath`（DSL 根目录） | 空 | 文件对话框初始目录 |
| `WidgetClassMap`（Tag 控件类映射） | 空 | tag → 宿主自定义类，**只在需要子类时才配**，留空即全原生 |
| `FontFamilyMap`（字体名映射） | 空 | Figma 字体名 → 字体资产路径 |
| `bGenerateBindingsHeaderOnBake`（烘焙后自动生成绑定头文件） | `false` | 烘焙成功后自动在 DSL 旁生成 `_Bindings.h` |

`WidgetClassMap` 留空是默认且推荐的状态：它在 DSL 里的等价物是节点上的 `Class="..."`，两者都只影响被点名的节点。

## 宿主适配

当项目有自己的控件子类时，用 `WidgetClassMap`（全局）或节点上的 `Class="..."`（单点）把 tag 指向宿主类：

```ini
+WidgetClassMap=(Key="Text",Value="/Script/MyGame.MyTextBlock")
```

```xml
<Text Name="Title" Text="Hello" Class="/Script/MyGame.MyTitleTextBlock"/>
```

两条硬性规则：

- **覆盖只能在同一类族里发生**。`<Text>` 的类必须是 `UTextBlock` 的子类，把 `UButton` 塞进去会直接报错 —— 否则 WBP 能建出来，但所有文本属性会被静默丢弃。
- **往返保持原类**。导出时若控件类不是该 tag 的原生类，会写出 `Class="..."`；纯原生类则不写，DSL 保持干净。

### 生成 C++ 绑定声明

`GenerateHeader` 按 DSL 生成配套的 `BindWidget` 成员，让 C++ 侧不用手写、也不会和 DSL 漂移：

```cpp
// Required includes:
//   #include "Components/VerticalBox.h"
//   #include "Components/TextBlock.h"

	/** <Vertical> */
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UVerticalBox> Root;

	/** <Text> */
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> Title;
```

几个细节：

- 类型按与烘焙完全相同的解析规则得出，`WidgetClassMap` 的宿主类会直接出现在声明里；生成的类型如果是宿主 C++ 类，会额外提示"自己加 include"。
- 嵌套 WBP（`Class` 指向 `_C` 生成类）退化为最近的 C++ 基类（通常是 `UUserWidget`），并在注释里给出真实资产路径 —— 生成类没有自己的 C++ 类型名。
- 填入嵌套 WBP 命名槽的控件也会生成声明，注释里带 `slot=<名字>`。
- 开启 `bGenerateBindingsHeaderOnBake` 后，每次 Bake/Rebake 成功都会自动刷新这个文件；生成失败只记 warning，不影响已保存的资产。

## 设计要点

- **槽属性属于子节点**：`Padding` / `HAlign` / `VAlign` / `Size="fill"` 写在子节点上，由父容器决定创建哪种 Slot。这与 UMG 的数据模型一致，不需要自定义 Slot 类。
- **`Padding` 与 `ContentPadding`**：`Padding` 是相对父容器的间距（Slot 属性）；`ContentPadding` 是 `Border` 自身的内容内边距。`UBorderSlot` 会把两者镜像到同一个值，导出时只保留 Border 节点上的那份，避免重复。
- **`SpacerSize`**：`Spacer` 自身的尺寸；`Size` 留给 Slot 的 `auto` / `fill`。
- **导出只写差异**：与控件自身 CDO 比较，默认值不落进 DSL，所以引擎默认的 `SelfHitTestInvisible`、`ShadowOffset="1,1"` 之类不会污染文件。
- **属性名去重**：导出时同名属性只保留第一个，并打 warning —— 重复键会产生非法 XML 并在回烘时静默丢数据。
- **嵌套 WBP 的命名槽**：`<UserWidget>` 的子节点必须写 `SlotName`。构建时实例保持未初始化，内容以 `NamedSlotBinding` 记录在资产上（与 UMG 设计器同一机制），因此不需要任何运行时代码，导出也能原样还原。
- **类覆盖受类族约束**：`Class` / `WidgetClassMap` 只能指向该 tag 原生类的子类，越界在类解析阶段就报错，不会留到属性应用时静默失败。
- **事件绑定是生成，不是配置**：`OnClicked="HandleConfirm"` 会在事件图里生成一个 `UK2Node_ComponentBoundEvent` 及其处理函数（UMG 表示"这个按钮有 OnClicked"的唯一方式）。重烘只增不减——删处理器等于删代码，所以 DSL 去掉绑定时蓝图里的实现会保留并打印 warning。

## 已知限制

- 重烘时如果 DSL 删掉了 C++ `BindWidget` 正在绑定的控件，编译会失败并拒绝保存 —— 这是预期行为，但仍需手动修正后重试。
- 同一次会话里连续重烘时，被丢弃的控件会 `Rename` 到 transient 包；若蓝图图表仍引用它，编译会报"引用已失效"，删掉对应节点即可。
- 界面文案（菜单、文件对话框、提示框、工程设置项）是简体中文硬编码，未接入 UE 的本地化流程；切换编辑器语言不会改变这些文本。日志与错误详情仍是英文，便于检索和搜索答案。

文档：[DSL 参考](Docs/dsl-reference.md) ｜ [增量重烘流程](Docs/incremental-rebake.md) ｜ [界面中文化与构建陷阱](Docs/ui-localization.md)
