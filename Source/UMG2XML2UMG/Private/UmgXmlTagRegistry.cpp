#include "UmgXmlTagRegistry.h"

#include "Blueprint/UserWidget.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/MenuAnchor.h"
#include "Components/NamedSlot.h"
#include "Components/Overlay.h"
#include "Components/ProgressBar.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Components/WrapBox.h"

namespace
{
    TArray<FXmlTagInfo>& GetTable()
    {
        // Built on first use: StaticClass() must not run during static initialization, when the
        // module's UObject classes may not be registered yet.
        static TArray<FXmlTagInfo> Table = []()
        {
            TArray<FXmlTagInfo> Result;
            auto Add = [&Result](const TCHAR* Tag, UClass* NativeClass, const TCHAR* IncludePath, bool bExportable = true)
            {
                Result.Add(FXmlTagInfo{ Tag, NativeClass, bExportable, IncludePath });
            };

            // Panels
            Add(TEXT("XmlUI"), UVerticalBox::StaticClass(), TEXT("Components/VerticalBox.h"), false);
            Add(TEXT("Vertical"), UVerticalBox::StaticClass(), TEXT("Components/VerticalBox.h"));
            Add(TEXT("Horizontal"), UHorizontalBox::StaticClass(), TEXT("Components/HorizontalBox.h"));
            Add(TEXT("Overlay"), UOverlay::StaticClass(), TEXT("Components/Overlay.h"));
            Add(TEXT("Canvas"), UCanvasPanel::StaticClass(), TEXT("Components/CanvasPanel.h"));
            Add(TEXT("Grid"), UUniformGridPanel::StaticClass(), TEXT("Components/UniformGridPanel.h"));
            Add(TEXT("WrapBox"), UWrapBox::StaticClass(), TEXT("Components/WrapBox.h"));
            Add(TEXT("ScrollBox"), UScrollBox::StaticClass(), TEXT("Components/ScrollBox.h"));

            // Layout / single-child
            Add(TEXT("SizeBox"), USizeBox::StaticClass(), TEXT("Components/SizeBox.h"));
            Add(TEXT("ScaleBox"), UScaleBox::StaticClass(), TEXT("Components/ScaleBox.h"));
            Add(TEXT("Border"), UBorder::StaticClass(), TEXT("Components/Border.h"));
            Add(TEXT("Button"), UButton::StaticClass(), TEXT("Components/Button.h"));
            Add(TEXT("MenuAnchor"), UMenuAnchor::StaticClass(), TEXT("Components/MenuAnchor.h"));

            // Leaves
            Add(TEXT("Text"), UTextBlock::StaticClass(), TEXT("Components/TextBlock.h"));
            Add(TEXT("Image"), UImage::StaticClass(), TEXT("Components/Image.h"));
            Add(TEXT("Spacer"), USpacer::StaticClass(), TEXT("Components/Spacer.h"));
            Add(TEXT("ProgressBar"), UProgressBar::StaticClass(), TEXT("Components/ProgressBar.h"));

            // Composition
            Add(TEXT("NamedSlot"), UNamedSlot::StaticClass(), TEXT("Components/NamedSlot.h"));
            Add(TEXT("UserWidget"), UUserWidget::StaticClass(), TEXT("Blueprint/UserWidget.h"));

            return Result;
        }();

        return Table;
    }

    int32 InheritanceDepth(const UClass* Derived, const UClass* Base)
    {
        int32 Depth = 0;
        for (const UClass* Current = Derived; Current; Current = Current->GetSuperClass())
        {
            if (Current == Base)
            {
                return Depth;
            }
            ++Depth;
            if (Depth > 64)
            {
                break;
            }
        }
        return MAX_int32;
    }
}

const TArray<FXmlTagInfo>& FXmlTagRegistry::All()
{
    return GetTable();
}

UClass* FXmlTagRegistry::NativeClassForTag(const FString& Tag)
{
    if (Tag.IsEmpty())
    {
        return nullptr;
    }

    for (const FXmlTagInfo& Info : GetTable())
    {
        if (Info.Tag.Equals(Tag, ESearchCase::IgnoreCase))
        {
            return Info.NativeClass;
        }
    }
    return nullptr;
}

FString FXmlTagRegistry::TagForClass(const UClass* WidgetClass)
{
    if (!WidgetClass)
    {
        return FString();
    }

    FString BestTag;
    int32 BestDepth = MAX_int32;

    for (const FXmlTagInfo& Info : GetTable())
    {
        if (!Info.bExportable || !Info.NativeClass)
        {
            continue;
        }

        const int32 Depth = InheritanceDepth(WidgetClass, Info.NativeClass);
        if (Depth < BestDepth)
        {
            BestDepth = Depth;
            BestTag = Info.Tag;
        }
    }

    return BestTag;
}

const TCHAR* FXmlTagRegistry::IncludePathForTag(const FString& Tag)
{
    for (const FXmlTagInfo& Info : GetTable())
    {
        if (Info.bExportable && Info.Tag.Equals(Tag, ESearchCase::IgnoreCase))
        {
            return Info.IncludePath;
        }
    }
    return nullptr;
}

FString FXmlTagRegistry::DescribeTags()
{
    TArray<FString> Tags;
    for (const FXmlTagInfo& Info : GetTable())
    {
        if (Info.bExportable)
        {
            Tags.Add(Info.Tag);
        }
    }
    return FString::Join(Tags, TEXT(", "));
}
