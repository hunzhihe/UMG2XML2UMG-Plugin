#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Blueprint/UserWidget.h"

#include "UmgXmlSettings.generated.h"

/** Project-level knobs for UMG2XML2UMG. Every entry is an *override*: with an empty config the
 *  plugin still round-trips through engine-native UMG classes only.
 *
 *  Display names and tooltips are in Simplified Chinese because this is what the Project Settings
 *  page shows; the code comments stay English. */
UCLASS(config = UMG2XML2UMG, defaultconfig, meta = (DisplayName = "UMG2XML2UMG"))
class UMG2XML2UMG_API UUmgXmlSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UUmgXmlSettings();

    /** Parent class of a baked WBP. Keep UUserWidget unless the host needs a shared base;
     *  anything else becomes the ParentClass written into the exported DSL. */
    UPROPERTY(config, EditAnywhere, Category = "常规",
        meta = (DisplayName = "控件蓝图基类", AllowAbstract = "false",
            ToolTip = "烘焙出的控件蓝图的父类。通常保持 UUserWidget；DSL 根节点的 ParentClass 属性可单独覆盖。"))
    TSoftClassPtr<UUserWidget> BaseWidgetClass;

    /** Initial directory of the DSL file dialogs. Empty means the project directory. */
    UPROPERTY(config, EditAnywhere, Category = "常规",
        meta = (DisplayName = "DSL 根目录", ToolTip = "文件选择对话框的初始目录，留空则使用工程目录。"))
    FString DslRootPath;

    /** Content path the baker writes WBP assets to. */
    UPROPERTY(config, EditAnywhere, Category = "常规",
        meta = (DisplayName = "烘焙输出目录", ToolTip = "烘焙生成的控件蓝图写入的内容路径。"))
    FString BakedBlueprintOutputPath = TEXT("/Game/UI");

    /** Write a `<Dsl>_Bindings.h` next to the DSL file whenever a bake or rebake succeeds. */
    UPROPERTY(config, EditAnywhere, Category = "常规",
        meta = (DisplayName = "烘焙后自动生成绑定头文件",
            ToolTip = "开启后，每次烘焙或重烘焙成功都会在 DSL 文件旁生成 文件名_Bindings.h。"))
    bool bGenerateBindingsHeaderOnBake = false;

    /** Optional tag -> widget class override (e.g. "Text" -> "/Script/MyGame.MyTextBlock").
     *  Only needed for host subclasses; tags without an entry use the engine-native class. */
    UPROPERTY(config, EditAnywhere, Category = "覆盖",
        meta = (DisplayName = "Tag 控件类映射",
            ToolTip = "把某个 tag 指向宿主自定义类，例如 Text -> /Script/MyGame.MyTextBlock。留空表示全部使用引擎原生类。"))
    TMap<FString, FString> WidgetClassMap;

    /** Optional Figma font-family name -> font asset path (e.g. "PingFang SC" -> "/Game/Fonts/PingFang.PingFang"). */
    UPROPERTY(config, EditAnywhere, Category = "覆盖",
        meta = (DisplayName = "字体名映射",
            ToolTip = "Figma 字体名到字体资产路径，例如 PingFang SC -> /Game/Fonts/PingFang.PingFang。"))
    TMap<FString, FString> FontFamilyMap;
};
