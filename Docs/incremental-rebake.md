# 增量重烘流程

本文说明 `UMG2XML2UMG.Rebake` 如何在不重建资产的前提下把一份 DSL 重新烘焙到已有的 Widget Blueprint，以及它为什么不会把资产弄坏。

面向两类读者：日常迭代的美术/策划看第 1–2 节和第 9 节；要改实现的人看第 3–8 节和第 10 节。

---

## 1. 什么时候用

| 场景 | 用哪个 |
|---|---|
| 第一次把 DSL 变成 WBP | `Bake`（CreateOnly） |
| 改完 DSL，要更新已有的 WBP | **`Rebake`（Recreate）** |
| 想改 WBP 但不希望被 DSL 覆盖 | 不要重烘，直接改 WBP —— 但下次重烘会覆盖 |
| 想换一个全新的 WBP | 换个输出路径 `Bake` |

`Rebake` 与 `Bake` 的唯一区别是目标资产已存在时的行为：

- `Bake`：直接失败，提示资产已存在。
- `Rebake`：原地重建，资产本身不删除，GUID、引用关系、控件对象身份尽量保留。

`Rebake` 的目标不存在时，等同于 `Bake`（会新建）。

---

## 2. 操作入口

**菜单**：`Level Editor → UMG2XML2UMG → 增量重烘焙到已有控件蓝图`

选一个 `.xml`，目标路径按约定推导：`<BakedBlueprintOutputPath>/WBP_<文件名>`。

**控制台**：

```
UMG2XML2UMG.Rebake <DslFile> [AssetPath]
```

`AssetPath` 省略时同样按约定推导；指定时必须是包路径（`/Game/UI/xxx`），不要带 `.uasset`。

**批处理 / CI**：

```
UnrealEditor-Cmd.exe <Project>.uproject -unattended -nullrhi ^
  -ExecCmds="UMG2XML2UMG.Rebake D:/ui/MainMenu.xml /Game/UI/WBP_MainMenu,QUIT_EDITOR"
```

`-ExecCmds` 多条命令用**逗号**分隔。

每次执行都会在 Output Log 打一行统计：

```
LogUmgXml: Rebaked /Game/UI/WBP_MainMenu: reused 12, created 3, discarded 2
```

这三个数字就是判断影响面的主要依据：`discarded` 不为 0 时，说明有控件被 DSL 删掉了，值得回头确认蓝图图表有没有引用它们。

---

## 3. 端到端流程

```mermaid
flowchart TD
    A[读取 DSL 文件] --> B[解析 XML + 校验 Name]
    B -->|失败| X[报错，资产完全未触碰]
    B --> C[确定 WBP 父类<br/>BaseWidgetClass 或根节点 ParentClass]
    C --> D[定位目标资产]
    D --> E{资产已存在?}
    E -->|否，按新建走| K[创建包与 WBP]
    E -->|是| F[预解析每个节点的类]
    F -->|失败| X
    F --> G[在临时 WidgetTree 里试构建整棵树]
    G -->|失败| X
    G --> H[开启编辑器事务]
    H --> I[解除现有控件树的父子绑定]
    I --> J[按 Name + 类分拣：复用 / 丢弃]
    J --> L[重建控件树<br/>命中复用的节点直接接管旧对象]
    K --> L
    L --> M[编译蓝图]
    M -->|失败| Y[不保存，提示 Ctrl+Z]
    M --> N[保存资产]
    N --> O[提交并打印 reused/created/discarded]
```

关键点：**前四步（解析、校验、预解析类、试构建）全程不碰目标资产**。真正开始改动资产，是从"开启编辑器事务"那一步开始的——此时已经确认这份 DSL 结构合法、类都能加载。

---

## 4. 三个阶段详解

### 4.1 预检（不动资产）

1. **解析与命名校验** — `FXmlDslParser::ParseString` + `ValidateNames`。Name 必须非空、只含 `[A-Za-z0-9_]`、全树唯一。UMG 会静默重命名重复控件，那样 `BindWidget` 就废了，所以这里直接拒绝。
2. **父类解析** — `BaseWidgetClass` 配置优先，DSL 根节点的 `ParentClass` 覆盖它。必须是 `UUserWidget` 子类。
3. **类预解析** — `CollectExpectedClasses` 递归对每个节点跑 `FXmlBuilder::ResolveWidgetClass`，产出 `Name → UClass*` 表。未知 tag 在这一步就停下，并列出所有合法 tag。
4. **试构建** — 在 `NewObject<UWidgetTree>(GetTransientPackage())` 上完整跑一遍 `BuildNode`。这一遍会真实构造控件，但全部落在临时包，随后 `MarkAsGarbage`。它专门用来抓结构错误：叶子节点挂了子节点、`Border` 塞了两个孩子之类。

这一步还会顺带把字体、贴图等资源加载进内存，所以正式构建时不会再有加载失败。

### 4.2 复用分拣

`PrepareExistingWidgets` 做三件事，顺序不能反：

```cpp
// 1. 先全部解除父子绑定
for (UWidget* W : Existing)
{
    if (UPanelWidget* Panel = Cast<UPanelWidget>(W))          Panel->ClearChildren();
    else if (UContentWidget* Content = Cast<UContentWidget>(W)) Content->SetContent(nullptr);
}
Tree->RootWidget = nullptr;

// 2. 再按 Name + 类分类
UClass* const* Expected = ExpectedClasses.Find(W->GetName());
if (Expected && *Expected && W->GetClass() == *Expected)  → 复用
else                                                      → 丢弃

// 3. 丢弃的释放名字
Tree->RemoveWidget(W);
W->Rename(*MakeUniqueObjectName(GetTransientPackage(), W->GetClass(), W->GetFName()).ToString(),
          GetTransientPackage(), REN_DontCreateRedirectors);
W->MarkAsGarbage();
```

**为什么必须先 detach 再分类**：清空父容器会让子控件从 `AllWidgets` 之外变得不可达，如果边遍历边清，后面的子控件就再也处理不到了。

**为什么丢弃要 Rename**：新建同名控件时对象名不能冲突。改名到 transient 包既腾出了名字，又保留了对象本身——如果蓝图图表还引用它，编译时会明确报"引用已失效"，而不是悄悄换成另一个对象。

### 4.3 重建、编译、保存

- `BuildNode` 带上了 `ReusableWidgets` 表：命中且类匹配的节点**不调用 `ConstructWidget`**，直接把旧对象接回来（先 `ResetToClassDefaults`，再应用 DSL 属性，最后挂到新父容器上）。
- 设置 `WidgetTree->RootWidget`，把 `bIsNewlyCreated` 置 false，然后 `CompileBlueprint`。这一遍是权威编译：`BindWidget` 缺失会真的报错。
- 编译通过才 `SavePackages`。

---

## 5. 复用判定表

| DSL 中的节点 | 资产中的同名控件 | 结果 |
|---|---|---|
| 存在，类解析为 `UTextBlock` | 存在，类正是 `UTextBlock` | **复用**，对象不变，属性重置后重新赋值 |
| 存在，类解析为 `UTextBlock` | 存在，但类是 `UButton` | **丢弃 + 新建**（类变了，对象无法复用） |
| 存在 | 不存在 | **新建** |
| 不存在 | 存在 | **丢弃** |

类比较用的是**精确相等**，不是 `IsChildOf`。原因：`Class="..."` 与 `WidgetClassMap` 都可能把某个 tag 指向宿主子类，只有完全一致才能安全复用，否则 `Instanced` 属性、Slate 构造都可能是另一套。

---

## 6. 属性重置

复用对象上会残留上一次烘焙写入的值。如果 DSL 这次不写 `Color`，旧红色就会一直留着——DSL 就不再是唯一真相。

所以复用前调用 `FXmlBuilder::ResetToClassDefaults`：

```cpp
for (TFieldIterator<FProperty> It(Widget->GetClass()); It; ++It)
{
    if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)) continue;
    if (Property->GetFName() == GET_MEMBER_NAME_CHECKED(UWidget, bIsVariable) ||
        Property->GetFName() == GET_MEMBER_NAME_CHECKED(UWidget, Slot))      continue;
    Property->CopyCompleteValue_InContainer(Widget, Defaults);
}
```

两个例外：

- `bIsVariable` 属于蓝图（决定控件是否成为变量、能否被 `BindWidget` 绑定），不属于 DSL，必须保留。
- `Slot` 已经被 detach 清空，由新父容器重新创建。

---

## 7. 失败与回滚

| 失败点 | 资产状态 | 用户需要做什么 |
|---|---|---|
| 解析 / 命名 / 父类 / 类预解析 / 试构建 | **完全未修改** | 按报错改 DSL，重新执行 |
| 重建过程中（几乎不会发生，已被试构建覆盖） | 内存已改、磁盘未存 | `Ctrl+Z` 撤销，或关闭资产不保存 |
| 蓝图编译失败（如 `BindWidget` 缺失） | 内存已改、磁盘未存 | `Ctrl+Z`，修正 DSL 或 C++ 后重试 |
| 保存失败（磁盘/权限） | 内存已改 | 手动另存 |

第三层保护是编辑器事务，只在 `GEditor` 有效时开启：

```cpp
TUniquePtr<FScopedTransaction> Transaction;
if (bRecreating && GEditor)
{
    Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("RebakeWidgetBlueprint", "Rebake Widget Blueprint"));
}
```

保存成功后调用 `Transaction->Cancel()`，因为磁盘已经是新状态，保留一条"撤销回旧状态"的记录反而容易让人误操作。

---

## 8. 实测结果

环境：UE 5.8，`UnrealEditor-Cmd -unattended -nullrhi`，单进程内串起 Bake → Rebake → Export。

**结构变更**

| 阶段 | DSL 内容 | 统计 |
|---|---|---|
| 首次 Bake | `Title(V1)` / `Row(Left, Right)` | `reused 0, created 5, discarded 0` |
| Rebake | `Title(V2, FontSize=40)` / `Row(Center, Right=R2)` | `reused 4, created 1, discarded 1` |

导出结果同步为新的四个控件，`Left` 消失，`Right` 文本更新，`Title` 字号生效。

**属性残留**

给 `Title` 加 `Color="#FFFF0000" ShadowOffset="2,2"` 重烘一次，再删掉这两个属性重烘一次，导出中这两个属性的出现次数为 **0**。

**坏 DSL 不破坏资产**

用含 `<NotARealTag Name="Bogus"/>` 的 DSL 重烘：预解析阶段报错并列出全部合法 tag，随后导出的内容与改动前**逐字节一致**。

**目标不存在**

对从未烘焙过的路径执行 `Rebake`：按新建处理，日志为 `Baked ... reused 0, created 5`。

---

## 9. 注意事项

- **DSL 是唯一真相**。重烘会覆盖 WBP 里的手工调整（位置、颜色、结构）。想在 WBP 里做一次性微调，就别再对同一路径重烘；或者把改动回写到 DSL。
- **删控件前先看图表**。DSL 删掉一个控件后，如果蓝图图表里还有指向它的节点，编译会失败并拒绝保存。报错信息里能看到控件名，删掉对应节点再重烘即可。
- **`BindWidget` 同理**。DSL 删掉 C++ 正在绑定的控件，编译失败，资产不保存——这是保护，不是 bug。
- **开着 WBP 编辑器时重烘**：资产是内存对象，重烘会直接改它，但编辑器视口不会自动重绘。重烘后切走再切回该 WBP 标签页即可看到新结构。
- **同一次会话里连续重烘**：被丢弃的控件会被 `Rename` 到 transient 包，`GetName()` 会带上临时后缀。这不影响功能，重新打开编辑器即消失。

---

## 10. 代码位置

| 职责 | 位置 |
|---|---|
| 模式枚举、Baker 入口 | `UmgXmlBaker.h`（`EXmlBakeMode`、`BakeString`） |
| 预检与试构建 | `UmgXmlBaker.cpp` → `BakeString` |
| 类预解析 | `UmgXmlBaker.cpp` → `CollectExpectedClasses` |
| 复用分拣 | `UmgXmlBaker.cpp` → `PrepareExistingWidgets` |
| 复用与属性重置 | `UmgXmlBuilder.cpp` → `BuildNode`、`ResetToClassDefaults` |
| 类解析顺序 | `UmgXmlBuilder.cpp` → `FXmlBuilder::ResolveWidgetClass` |
| 控制台命令 | `UMG2XML2UMGEditor.cpp` → `RebakeCommand` |

相关文档：[DSL 参考](dsl-reference.md) ｜ [README](../README.md)
