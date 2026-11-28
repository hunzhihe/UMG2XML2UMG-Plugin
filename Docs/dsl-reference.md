# UMG2XML2UMG DSL 参考

## 文档结构

```xml
<?xml version="1.0" encoding="utf-8"?>
<Vertical Name="Root">
  <Text Name="Title" Text="Hello"/>
</Vertical>
```

- 根节点可以是任意 tag，它就是 WBP 的根控件。
- `Name` 必填、全树唯一、只允许 `[A-Za-z0-9_]`。名称即 WBP 中的控件名，也是 `BindWidget` 的匹配依据。
- 根节点额外支持 `ParentClass="/Script/Module.MyUserWidgetBase"`，决定 WBP 自身的父类；不要写 `Class`。
- 节点可以写 `Class="..."` 强制指定控件类（宿主子类、嵌套 WBP）。写了 `Class` 就不再查 tag 表，但**该类必须是该 tag 原生类的子类**（`<Text>` 只能是 `UTextBlock` 家族），否则直接报错。

## 值语法

| 类型 | 写法 | 示例 |
|---|---|---|
| Color | `#RRGGBB` / `#AARRGGBB` / `(R,G,B)` / `(R,G,B,A)`，通道 0-255 | `#FF3355FF` |
| Margin | `全部` / `水平,垂直` / `左,上,右,下` | `16`、`8,4`、`100,16,16,32` |
| Vector2D | `X,Y` | `320,120` |
| Bool | `true` / `false` / `1` / `0` | `true` |
| 枚举 | 大小写不敏感；可写短名或完整名 | `Center` 等价 `ETextJustify::Center` |
| ChildSize | `auto` / `fill` / `fill:权重` | `fill:1.5` |

## Tag 表

| Tag | 原生类 | 子节点 |
|---|---|---|
| `Vertical` | `UVerticalBox` | 任意 |
| `Horizontal` | `UHorizontalBox` | 任意 |
| `Overlay` | `UOverlay` | 任意 |
| `Canvas` | `UCanvasPanel` | 任意 |
| `Grid` | `UUniformGridPanel` | 任意 |
| `WrapBox` | `UWrapBox` | 任意 |
| `ScrollBox` | `UScrollBox` | 任意 |
| `SizeBox` | `USizeBox` | 1 个 |
| `ScaleBox` | `UScaleBox` | 1 个 |
| `Border` | `UBorder` | 1 个 |
| `Button` | `UButton` | 1 个 |
| `MenuAnchor` | `UMenuAnchor` | 1 个 |
| `NamedSlot` | `UNamedSlot` | 1 个 |
| `Text` | `UTextBlock` | 无 |
| `Image` | `UImage` | 无 |
| `Spacer` | `USpacer` | 无 |
| `ProgressBar` | `UProgressBar` | 无 |
| `UserWidget` | 由 `Class` 指定 | 命名槽内容（须带 `SlotName`） |

`XmlUI` 是 `Vertical` 的输入别名（历史习惯），导出一律写 `Vertical`。

## 通用属性（所有控件）

| 属性 | 类型 | 说明 |
|---|---|---|
| `Visibility` | ESlateVisibility | `Visible` / `Collapsed` / `Hidden` / `HitTestInvisible` / `SelfHitTestInvisible` |
| `Visible` | Bool | 只读入：`false` 等价 `Collapsed` |
| `Opacity` | Float | 渲染不透明度 |
| `Enabled` | Bool | |
| `ToolTip` | String | |

## 事件绑定

属性名写成**控件类上的多播委托名**，就表示绑定该事件：

```xml
<Button Name="Confirm" OnClicked="HandleConfirm">
  <Text Name="ConfirmLabel" Text="OK"/>
</Button>

<Button Name="Cancel" OnClicked="true">
  <Text Name="CancelLabel" Text="Cancel"/>
</Button>
```

- 属性名必须与该控件类上的 `FMulticastDelegateProperty` 完全一致：`OnClicked`、`OnPressed`、`OnHovered`、`OnCheckStateChanged` 等。写错会报错并指出控件类名。
- 值的三种写法：
  - `OnClicked="HandleConfirm"` —— 指定生成的处理器函数名；
  - `OnClicked="true"` 或 `OnClicked=""` —— 由引擎按 `BndEvt__<BP>_<Widget>_<Node>_<Signature>` 自动命名；
  - 不写该属性 —— 不绑定。
- 被绑定的控件会自动成为 Blueprint 变量（`bIsVariable`）：绑定要通过 skeleton 类解析控件，不是可选项。
- 生成的只是**空的事件桩**，逻辑在蓝图里填。重烘既不覆盖也不删除已有逻辑。
- 反过来，如果 DSL 去掉了某个绑定，蓝图里的处理器会**保留**并打印 warning —— 删除处理器等于删除代码，所以 DSL 与蓝图在这一项上允许有偏差。

## 控件属性

### Text → UTextBlock

| 属性 | 类型 | 说明 |
|---|---|---|
| `Text` | String | 也可用元素文本 `<Text Name="A">Hello</Text>` |
| `FontSize` | Int | |
| `FontFamily` | String | 经 `FontFamilyMap` 解析为字体资产；未映射时保留默认字体并记录错误 |
| `Color` | Color | |
| `Justification` | ETextJustify | `Left` / `Center` / `Right` |
| `WrapTextAt` | Float | > 0 时同时开启自动换行 |
| `ShadowColor` | Color | |
| `ShadowOffset` | Vector2D | |

### Image → UImage

| 属性 | 类型 | 说明 |
|---|---|---|
| `Texture` | 资产路径 | Texture2D 或 MaterialInterface |
| `Color` | Color | |
| `DrawAs` | ESlateBrushDrawType | `Image` / `Box` / `Border` / `RoundedBox` / `NoDrawType` |
| `BrushMargin` | Margin | 九宫格边距 |
| `DesiredSize` | Vector2D | 期望尺寸（写入 `Brush.ImageSize`） |

### Button → UButton

| 属性 | 类型 | 说明 |
|---|---|---|
| `Color` | Color | 背景色 |

按钮文字请用子节点：`<Button Name="Ok"><Text Name="OkLabel" Text="OK"/></Button>`。原生 `UButton` 没有文本属性，写 `Text` 会报错。

### ProgressBar → UProgressBar

| 属性 | 类型 |
|---|---|
| `Percent` | Float，自动钳制到 0-1 |
| `FillColor` | Color |

### Spacer → USpacer

| 属性 | 类型 | 说明 |
|---|---|---|
| `SpacerSize` | Vector2D 或 Float | 自身尺寸；`Size` 留给槽 |

### SizeBox → USizeBox

`Width`、`Height`、`MinWidth`、`MaxWidth`、`MinHeight`、`MaxHeight`（Float）。

### ScaleBox → UScaleBox

`Stretch`（`ScaleToFit` 等）、`StretchDirection`（`Both` / `DownOnly` / `UpOnly`）。

### Border → UBorder

| 属性 | 类型 | 说明 |
|---|---|---|
| `BrushColor` | Color | |
| `ContentPadding` | Margin | 自身内容内边距（区别于槽的 `Padding`） |
| `HAlign` / `VAlign` | 枚举 | 内容对齐 |

### ScrollBox → UScrollBox

`Orientation`（`Horizontal` / `Vertical`）、`ScrollBarVisibility`（ESlateVisibility）。

### Grid → UUniformGridPanel

`SlotPadding`（Margin）。

### WrapBox → UWrapBox

`InnerSlotPadding`（Vector2D）。

### MenuAnchor → UMenuAnchor

`Placement`（`BelowAnchor` 等 EMenuPlacement 短名）。

### UserWidget

`Class="/Game/UI/WBP_Child.WBP_Child_C"` 或 `Class="/Script/MyModule.MyUserWidget"`。

子节点会填入该 WBP 暴露的命名槽，**必须带 `SlotName`**，值是该 WBP 里某个 `NamedSlot` 控件的名字：

```xml
<UserWidget Name="Child" Class="/Game/UI/WBP_Child.WBP_Child_C">
  <Text Name="Injected" SlotName="ContentSlot" Text="Hi"/>
</UserWidget>
```

- 一个槽只能放一个控件；同一个 `SlotName` 写两次会报错。
- `SlotName` 不存在时会报错并列出该 WBP 的可用槽。
- 语义与在 UMG 设计器里把控件拖进嵌套 WBP 的命名槽完全一致：内容以 `NamedSlotBinding` 记录在 WBP 资产上，不需要任何运行时代码；导出时会带 `SlotName` 还原成同样的 DSL。
- 纯 C++ 的 `UUserWidget` 子类没有蓝图命名槽，这里会报 `available slots: none`。

## 槽属性（写在子节点上，由父容器决定）

| 父容器 | 可用属性 |
|---|---|
| `Vertical` / `Horizontal` | `Padding`、`HAlign`、`VAlign`、`Size`（auto/fill/fill:权重） |
| `Overlay` | `Padding`、`HAlign`、`VAlign` |
| `ScrollBox` | `Padding`、`HAlign`、`VAlign` |
| `WrapBox` | `Padding`、`HAlign`、`VAlign` |
| `SizeBox` | `Padding`、`HAlign`、`VAlign` |
| `Grid` | `Row`、`Column`、`HAlign`、`VAlign` |
| `Canvas` | `Position`、`Size`、`Anchors`、`Alignment`、`AutoSize`、`ZOrder` |
| `Border` | 无（由 Border 节点的 `ContentPadding` / `HAlign` / `VAlign` 表达） |

`Anchors` 写法为 `最小X,最小Y,最大X,最大Y`，例如铺满：`Anchors="0,0,1,1"`。

> `UBorderSlot` 会把它的 Padding / HAlign / VAlign 镜像到父 `UBorder` 上，两者是同一个值。所以写在 Border **子节点**上的 `HAlign` / `VAlign` 在导出时会被归一化到 Border 节点上，视觉等价、往返稳定。

## 完整示例

```xml
<?xml version="1.0" encoding="utf-8"?>
<Vertical Name="Root" ParentClass="/Script/UMG.UserWidget">
  <SizeBox Name="HeaderBox" Height="72">
    <Border Name="HeaderBg" BrushColor="#FF1E1E1E" ContentPadding="16,0">
      <Horizontal Name="HeaderRow" VAlign="Center">
        <Text Name="Title" Text="Settings" FontSize="28"/>
        <Spacer Name="HeaderGap" SpacerSize="1,1" Size="fill"/>
        <Button Name="CloseButton">
          <Text Name="CloseLabel" Text="X" FontSize="20"/>
        </Button>
      </Horizontal>
    </Border>
  </SizeBox>

  <ScrollBox Name="ContentScroll" Padding="16" Size="fill">
    <Vertical Name="ContentColumn">
      <Text Name="Hint" Text="Apply changes?" WrapTextAt="480" Color="#FFB0B0B0"/>
      <ProgressBar Name="LoadBar" Percent="0.35" FillColor="#FF4CAF50" Padding="0,12"/>
    </Vertical>
  </ScrollBox>
</Vertical>
```
