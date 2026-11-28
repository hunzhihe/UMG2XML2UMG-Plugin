# 编辑器界面中文化与构建陷阱

记录一次把插件界面全部改成中文的改动，以及过程中踩到的两个构建问题。后者不只适用于中文化，任何改动 Public 头的工作都会遇到。

---

## 1. 为什么这样做

插件的使用者是中文团队，菜单项、文件对话框和提示框原本都是英文（`Bake DSL to Widget Blueprint`、`Select an XML DSL file`…）。这些是最先被看到的界面，翻译成本低、收益直接。

工程设置页一并处理：`UDeveloperSettings` 的属性和分类默认显示英文变量名（`Base Widget Class`、`General`），对不熟悉代码的使用者不友好。

---

## 2. 改动范围

| 位置 | 文件 | 改动 |
|---|---|---|
| 主菜单条目与 tooltip | `UmgXmlBaker.cpp` | 4 个菜单项、子菜单 tooltip |
| 文件对话框 | `UmgXmlBaker.cpp` / `UmgXmlDslExporter.cpp` / `UmgXmlHeaderGenerator.cpp` | 标题、过滤器描述 |
| 结果提示框 | 同上 | 成功/失败文案 |
| 工程设置 | `UmgXmlSettings.h` | `Category`、`DisplayName`、`ToolTip` |

具体文案：

| 原文 | 现在 |
|---|---|
| Bake DSL to Widget Blueprint | 烘焙 DSL 为控件蓝图 |
| Rebake DSL into existing Widget Blueprint | 增量重烘焙到已有控件蓝图 |
| Generate C++ Bindings Header from DSL | 从 DSL 生成 C++ 绑定头文件 |
| Export Widget Blueprint to DSL | 导出控件蓝图为 DSL |
| Select an XML DSL file | 选择 XML DSL 文件 |
| All files | 所有文件 |

工程设置的分类由 `General` / `Overrides` 改为 `常规` / `覆盖`，每项都加了中文 `DisplayName` 与 `ToolTip`。`UCLASS` 的 `DisplayName` 保持 `UMG2XML2UMG`，不翻译品牌名。

---

## 3. 有意保留英文的部分

| 内容 | 原因 |
|---|---|
| `UE_LOG` 日志 | 日志用于排查，英文更利于检索；夹杂类名/属性名时中英混排反而更难扫 |
| 错误详情（`OutError`） | 同上，且这些字符串会进日志与提示框，两条路径共用同一份文本 |
| 代码注释 | 与代码库其余部分一致 |
| 品牌名 `UMG2XML2UMG` | 产品名 |

代价：提示框里会出现「中文标题 + 英文原因」的混排。这是刻意取舍 —— 定位问题时英文原因更容易搜索。

---

## 4. 编码：一次改动走两条不同的路

UE 的 Windows 工具链已经默认加 `/utf-8`（`Engine/Source/Programs/UnrealBuildTool/Platform/Windows/VCToolChain.cs:708`），所以源文件**不需要 BOM**，直接写中文即可。

但字符串进入二进制的方式有两种，验证时要分开找：

### 4.1 `LOCTEXT` / `TEXT` → UTF-16

菜单与对话框文案走 `LOCTEXT`，编译成 `TCHAR` 宽字符串：

```cpp
LOCTEXT("BakeDsl", "烘焙 DSL 为控件蓝图")
```

二进制里是 UTF-16LE 字节序列。

### 4.2 `UPROPERTY` 的 `meta` → UTF-8 窄字符串

```cpp
UPROPERTY(config, EditAnywhere, Category = "常规",
    meta = (DisplayName = "控件蓝图基类", ToolTip = "烘焙出的控件蓝图的父类。…"))
```

UHT 会把中文转成 UTF-8 十六进制转义，写进 `.gen.cpp`：

```cpp
{ "DisplayName", "\xe6\x8e\xa7\xe4\xbb\xb6\xe8\x93\x9d\xe5\x9b\xbe\xe5\x9f\xba\xe7\xb1\xbb" },
```

这是**窄字符串**，由 `FMetaDataPairParam` 的 `ValueUTF8` 字段在运行时按 UTF-8 解析。

所以：**用 UTF-16 解码搜不到设置项名称，用 UTF-8 解码搜不到菜单文案** —— 两者都对，只是编码不同。

---

## 5. 怎么验证中文真的进了二进制

没有 GUI 的 headless 环境无法截图，直接查字节最可靠：

```powershell
$dll = "...\Binaries\Win64\UnrealEditor-UMG2XML2UMGEditor.dll"
$bytes = [System.IO.File]::ReadAllBytes($dll)

# 菜单文案（UTF-16）
[System.Text.Encoding]::Unicode.GetString($bytes).Contains("烘焙 DSL 为控件蓝图")

# 设置项（UTF-8）
[System.Text.Encoding]::UTF8.GetString($bytes).Contains("控件蓝图基类")
```

12 条关键字符串全部命中即说明编码正确、没有乱码或截断。

这个检查值得保留：中文化最容易出问题的地方不是文案本身，而是源码编码与编译器解析不一致，表现是界面出现乱码而编译完全正常。

---

## 6. 构建陷阱：改 Public 头后增量编译会静默失败

### 现象

改完 `UmgXmlSettings.h`（Public 头，加了 `UCLASS` meta 与中文）后编译：

```
Compile [x64] UmgXmlSettings.cpp: Exited with error code 1 . The build will fail.
Compile [x64] UmgXmlDslExporter.cpp: Exited with error code 1 . The build will fail.
Compile [x64] UmgXmlBaker.cpp: Exited with error code 1 . The build will fail.
Compile [x64] UMG2XML2UMG.cpp: Exited with error code 1 . The build will fail.
Result: Failed (OtherCompilationError)
```

特征：

- **多个文件同时失败**，且都 include 了那个 Public 头；
- **没有任何 `error C####` 诊断**，UBT 不转发 cl 的 stderr；
- **耗时极短**（0.5–1 秒），说明编译器根本没开始解析；
- `-NoUBA`、`-Verbose`、`-MaxParallelActions=1` 都拿不到更多信息。

### 处理

```bash
rm -rf Plugins/UMG2XML2UMG/Intermediate
```

重新编译，一次通过。代价是该模块全量重编（14 个 cpp，约 1–2 分钟）。

### 判定规则

这个问题与"代码写错了"的区别很明确：

| | 缓存失效 | 真实编译错误 |
|---|---|---|
| 失败文件数 | 所有 include 该头的文件 | 通常只有出错的那个 |
| 是否有 `error C####` | 没有 | 有 |
| 耗时 | < 1 秒 | 数秒以上 |

三者同时满足就清 Intermediate，不要去猜代码。

本次会话中它出现了两次（一次是改 `UmgXmlBuilder.h`，一次是 `UmgXmlSettings.h`），两次都是清缓存即解。**已经把规则固定为：动 Public 头 → 先删 Intermediate 再编译。**

### 补充：UBT 不转发编译器诊断

即使不是缓存问题，UE 5.8 的 UBT 在 `-NoUBA` 下也可能吞掉 cl 的 stderr，只留一行 `Exited with error code 1`。直接调 `cl.exe` 会被执行策略拦截，`-Verbose` 也无效。

可行手段：

1. 先清 Intermediate 排除缓存；
2. 仍有问题就做**二分**：注释掉可疑改动的一半，看失败范围是否变化；
3. `Intermediate/.../*.sarif` 是编译器诊断的另一个出口，但只在真正产生诊断时才有内容。

---

## 7. 如果要接 UE 本地化流程

现在的中文是硬编码字面量。将来要做多语言时：

- 所有界面文案都已用 `LOCTEXT` 包裹，key 稳定（`BakeDsl`、`RebakeDsl`、`HeaderFailed` 等），可以直接被 GatherText 提取；
- 工程设置项的 `DisplayName` / `ToolTip` 是 `meta` 数据，不走 `LOCTEXT`，需要改为 `NSLOCTEXT` 或在中文化资源里单独处理；
- 需要新增 `Config/Localization/` 与 `DefaultEngine.ini` 的 `LocalizationPaths`，然后走 `GatherText → Export → Import` 常规流程。

在当前阶段这是过度设计：单一语言团队，硬编码的维护成本远低于本地化管线。

---

## 8. 改动文件清单

```
Source/UMG2XML2UMG/Public/UmgXmlSettings.h          # 分类、显示名、说明
Source/UMG2XML2UMGEditor/Private/UmgXmlBaker.cpp    # 菜单、对话框、提示
Source/UMG2XML2UMGEditor/Private/UmgXmlDslExporter.cpp
Source/UMG2XML2UMGEditor/Private/UmgXmlHeaderGenerator.cpp
README.md                                            # 菜单名、配置显示名列、限制说明
Docs/incremental-rebake.md                           # 菜单路径
```

相关文档：[DSL 参考](dsl-reference.md) ｜ [增量重烘流程](incremental-rebake.md) ｜ [README](../README.md)
