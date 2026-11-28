#include "UmgXmlBuilder.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ContentWidget.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/MenuAnchor.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/SlateWrapperTypes.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Widget.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Engine/Blueprint.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "UmgXmlTagRegistry.h"
#include "UmgXmlValue.h"

namespace
{
    void ReportError(FString& OutError, const FXmlWidgetDesc& Node, const FString& Message)
    {
        OutError += FString::Printf(TEXT("<%s Name=\"%s\">: %s\n"), *Node.Tag, *Node.Name, *Message);
    }

    UClass* LoadWidgetClass(const FString& ClassPath)
    {
        if (ClassPath.IsEmpty())
        {
            return nullptr;
        }

        if (UClass* LoadedClass = LoadClass<UWidget>(nullptr, *ClassPath))
        {
            return LoadedClass;
        }

        // Asset path of a WBP ("/Game/UI/WBP_X") instead of its generated class ("..._C").
        if (const UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *ClassPath))
        {
            return Blueprint->GeneratedClass;
        }

        return nullptr;
    }

    const FString* FindClassOverride(const FXmlWidgetDesc& Node, const FXmlBuildContext& Context)
    {
        if (!Context.WidgetClassMap)
        {
            return nullptr;
        }
        if (const FString* Found = Context.WidgetClassMap->Find(Node.Tag))
        {
            return Found;
        }
        // XmlUI is the root alias of Vertical and inherits its override.
        if (Node.Tag.Equals(TEXT("XmlUI"), ESearchCase::IgnoreCase))
        {
            return Context.WidgetClassMap->Find(TEXT("Vertical"));
        }
        return nullptr;
    }

    template <typename TSlotType>
    void ApplyPaddingAndAlignment(TSlotType* Slot, const FXmlWidgetDesc& Node)
    {
        if (const FString* Value = Node.Find(TEXT("Padding")))
        {
            FMargin Margin;
            if (FXmlValue::Margin(*Value, Margin))
            {
                Slot->SetPadding(Margin);
            }
        }
        if (const FString* Value = Node.Find(TEXT("HAlign")))
        {
            EHorizontalAlignment Alignment;
            if (UmgXmlEnumValue(*Value, Alignment))
            {
                Slot->SetHorizontalAlignment(Alignment);
            }
        }
        if (const FString* Value = Node.Find(TEXT("VAlign")))
        {
            EVerticalAlignment Alignment;
            if (UmgXmlEnumValue(*Value, Alignment))
            {
                Slot->SetVerticalAlignment(Alignment);
            }
        }
    }

    template <typename TSlotType>
    void ApplyChildSize(TSlotType* Slot, const FXmlWidgetDesc& Node)
    {
        if (const FString* Value = Node.Find(TEXT("Size")))
        {
            FSlateChildSize ChildSize;
            if (FXmlValue::ChildSize(*Value, ChildSize))
            {
                Slot->SetSize(ChildSize);
            }
        }
    }

    /** True when the node actually carries a slot attribute, so unknown slot types stay quiet otherwise. */
    FString JoinSlotNames(const TArray<FName>& SlotNames)
    {
        if (SlotNames.Num() == 0)
        {
            return TEXT("none");
        }

        TArray<FString> Parts;
        Parts.Reserve(SlotNames.Num());
        for (const FName& SlotName : SlotNames)
        {
            Parts.Add(SlotName.ToString());
        }
        return FString::Join(Parts, TEXT(", "));
    }

    bool HasAnySlotAttribute(const FXmlWidgetDesc& Node)
    {
        static const TCHAR* SlotKeys[] = {
            TEXT("Padding"), TEXT("HAlign"), TEXT("VAlign"), TEXT("Size"),
            TEXT("Position"), TEXT("Anchors"), TEXT("Alignment"), TEXT("AutoSize"), TEXT("ZOrder"),
            TEXT("Row"), TEXT("Column")
        };

        for (const TCHAR* Key : SlotKeys)
        {
            if (Node.Has(Key))
            {
                return true;
            }
        }
        return false;
    }

    bool ParseAnchors(const FString& In, FAnchors& OutAnchors)
    {
        TArray<FString> Parts;
        In.TrimStartAndEnd().ParseIntoArray(Parts, TEXT(","), true);
        if (Parts.Num() != 4)
        {
            return false;
        }

        float Values[4];
        for (int32 Index = 0; Index < 4; ++Index)
        {
            if (!FXmlValue::Float(Parts[Index], Values[Index]))
            {
                return false;
            }
        }

        OutAnchors = FAnchors(Values[0], Values[1], Values[2], Values[3]);
        return true;
    }

    void ApplyCanvasSlot(UCanvasPanelSlot* Slot, const FXmlWidgetDesc& Node)
    {
        if (const FString* Value = Node.Find(TEXT("Position")))
        {
            FVector2D Position;
            if (FXmlValue::Vector2D(*Value, Position))
            {
                Slot->SetPosition(Position);
            }
        }
        if (const FString* Value = Node.Find(TEXT("Size")))
        {
            FVector2D Size;
            if (FXmlValue::Vector2D(*Value, Size))
            {
                Slot->SetSize(Size);
            }
        }
        if (const FString* Value = Node.Find(TEXT("Anchors")))
        {
            FAnchors Anchors;
            if (ParseAnchors(*Value, Anchors))
            {
                Slot->SetAnchors(Anchors);
            }
        }
        if (const FString* Value = Node.Find(TEXT("Alignment")))
        {
            FVector2D Alignment;
            if (FXmlValue::Vector2D(*Value, Alignment))
            {
                Slot->SetAlignment(Alignment);
            }
        }
        if (const FString* Value = Node.Find(TEXT("AutoSize")))
        {
            bool bAutoSize = false;
            if (FXmlValue::Bool(*Value, bAutoSize))
            {
                Slot->SetAutoSize(bAutoSize);
            }
        }
        if (const FString* Value = Node.Find(TEXT("ZOrder")))
        {
            int32 ZOrder = 0;
            if (FXmlValue::Int(*Value, ZOrder))
            {
                Slot->SetZOrder(ZOrder);
            }
        }
    }

    void ApplyUniformGridSlot(UUniformGridSlot* Slot, const FXmlWidgetDesc& Node)
    {
        if (const FString* Value = Node.Find(TEXT("Row")))
        {
            int32 Row = 0;
            if (FXmlValue::Int(*Value, Row))
            {
                Slot->SetRow(Row);
            }
        }
        if (const FString* Value = Node.Find(TEXT("Column")))
        {
            int32 Column = 0;
            if (FXmlValue::Int(*Value, Column))
            {
                Slot->SetColumn(Column);
            }
        }
        if (const FString* Value = Node.Find(TEXT("HAlign")))
        {
            EHorizontalAlignment Alignment;
            if (UmgXmlEnumValue(*Value, Alignment))
            {
                Slot->SetHorizontalAlignment(Alignment);
            }
        }
        if (const FString* Value = Node.Find(TEXT("VAlign")))
        {
            EVerticalAlignment Alignment;
            if (UmgXmlEnumValue(*Value, Alignment))
            {
                Slot->SetVerticalAlignment(Alignment);
            }
        }
    }

    void ApplyTextAttributes(UTextBlock* TextBlock, const FXmlWidgetDesc& Node, const FXmlBuildContext& Context, FString& OutError)
    {
        if (Node.Has(TEXT("Text")) || !Node.Content.IsEmpty())
        {
            TextBlock->SetText(FText::FromString(Node.Get(TEXT("Text"), Node.Content)));
        }

        if (const FString* Value = Node.Find(TEXT("Color")))
        {
            FLinearColor Color;
            if (FXmlValue::Color(*Value, Color))
            {
                TextBlock->SetColorAndOpacity(FSlateColor(Color));
            }
            else
            {
                ReportError(OutError, Node, FString::Printf(TEXT("Color \"%s\" is not a valid color"), **Value));
            }
        }

        if (const FString* Value = Node.Find(TEXT("Justification")))
        {
            ETextJustify::Type Justification;
            if (UmgXmlEnumValue(*Value, Justification))
            {
                TextBlock->SetJustification(Justification);
            }
        }

        if (const FString* Value = Node.Find(TEXT("WrapTextAt")))
        {
            float WrapTextAt = 0.f;
            if (FXmlValue::Float(*Value, WrapTextAt))
            {
                TextBlock->SetWrapTextAt(WrapTextAt);
                TextBlock->SetAutoWrapText(WrapTextAt > 0.f);
            }
        }

        if (const FString* Value = Node.Find(TEXT("ShadowColor")))
        {
            FLinearColor ShadowColor;
            if (FXmlValue::Color(*Value, ShadowColor))
            {
                TextBlock->SetShadowColorAndOpacity(ShadowColor);
            }
        }

        if (const FString* Value = Node.Find(TEXT("ShadowOffset")))
        {
            FVector2D ShadowOffset;
            if (FXmlValue::Vector2D(*Value, ShadowOffset))
            {
                TextBlock->SetShadowOffset(ShadowOffset);
            }
        }

        const FString* FontSizeValue = Node.Find(TEXT("FontSize"));
        const FString* FontFamilyValue = Node.Find(TEXT("FontFamily"));
        if (FontSizeValue || FontFamilyValue)
        {
            FSlateFontInfo Font = TextBlock->GetFont();

            if (FontSizeValue)
            {
                int32 FontSize = 0;
                if (FXmlValue::Int(*FontSizeValue, FontSize) && FontSize > 0)
                {
                    Font.Size = FontSize;
                }
                else
                {
                    ReportError(OutError, Node, FString::Printf(TEXT("FontSize \"%s\" must be a positive integer"), **FontSizeValue));
                }
            }

            if (FontFamilyValue)
            {
                if (UObject* FontAsset = FXmlBuilder::ResolveFontFamily(*FontFamilyValue, Context))
                {
                    Font.FontObject = FontAsset;
                }
                else
                {
                    ReportError(OutError, Node, FString::Printf(
                        TEXT("FontFamily \"%s\" is not in FontFamilyMap; keeping the default font"), **FontFamilyValue));
                }
            }

            TextBlock->SetFont(Font);
        }
    }

    void ApplyImageAttributes(UImage* Image, const FXmlWidgetDesc& Node, FString& OutError)
    {
        FSlateBrush Brush = Image->GetBrush();
        bool bBrushChanged = false;

        if (const FString* Value = Node.Find(TEXT("Texture")))
        {
            UObject* Resource = LoadObject<UObject>(nullptr, **Value);
            if (!Resource)
            {
                ReportError(OutError, Node, FString::Printf(TEXT("Texture \"%s\" could not be loaded"), **Value));
            }
            else
            {
                Brush.SetResourceObject(Resource);
                bBrushChanged = true;
            }
        }

        if (const FString* Value = Node.Find(TEXT("DrawAs")))
        {
            ESlateBrushDrawType::Type DrawType;
            if (UmgXmlEnumValue(*Value, DrawType))
            {
                Brush.DrawAs = DrawType;
                bBrushChanged = true;
            }
        }

        if (const FString* Value = Node.Find(TEXT("BrushMargin")))
        {
            FMargin Margin;
            if (FXmlValue::Margin(*Value, Margin))
            {
                Brush.Margin = Margin;
                bBrushChanged = true;
            }
        }

        if (bBrushChanged)
        {
            Image->SetBrush(Brush);
        }

        if (const FString* Value = Node.Find(TEXT("DesiredSize")))
        {
            FVector2D DesiredSize;
            if (FXmlValue::Vector2D(*Value, DesiredSize))
            {
                Image->SetDesiredSizeOverride(DesiredSize);
            }
        }

        if (const FString* Value = Node.Find(TEXT("Color")))
        {
            FLinearColor Color;
            if (FXmlValue::Color(*Value, Color))
            {
                Image->SetColorAndOpacity(Color);
            }
        }
    }
}

UClass* FXmlBuilder::ResolveWidgetClass(const FXmlWidgetDesc& Node, const FXmlBuildContext& Context, FString& OutError)
{
    UClass* ResolvedClass = nullptr;
    FString Source;

    if (!Node.ClassPath.IsEmpty())
    {
        ResolvedClass = LoadWidgetClass(Node.ClassPath);
        Source = FString::Printf(TEXT("Class=\"%s\""), *Node.ClassPath);
        if (!ResolvedClass)
        {
            ReportError(OutError, Node, FString::Printf(
                TEXT("%s could not be loaded; use /Script/Module.Class or /Game/Path/WBP.WBP_C"), *Source));
            return nullptr;
        }
    }
    else if (const FString* OverridePath = FindClassOverride(Node, Context))
    {
        ResolvedClass = LoadWidgetClass(*OverridePath);
        Source = FString::Printf(TEXT("WidgetClassMap[\"%s\"]"), *Node.Tag);
        if (!ResolvedClass)
        {
            ReportError(OutError, Node, FString::Printf(TEXT("%s points at \"%s\", which could not be loaded"), *Source, **OverridePath));
            return nullptr;
        }
    }
    else
    {
        ResolvedClass = FXmlTagRegistry::NativeClassForTag(Node.Tag);
        if (!ResolvedClass)
        {
            ReportError(OutError, Node, FString::Printf(
                TEXT("unknown tag; known tags are: %s"), *FXmlTagRegistry::DescribeTags()));
            return nullptr;
        }
    }

    if (!ResolvedClass->IsChildOf(UWidget::StaticClass()))
    {
        ReportError(OutError, Node, FString::Printf(TEXT("%s is not a UWidget subclass"), *ResolvedClass->GetName()));
        return nullptr;
    }

    if (ResolvedClass->HasAnyClassFlags(CLASS_Abstract))
    {
        ReportError(OutError, Node, FString::Printf(
            TEXT("%s is abstract; add a Class attribute naming a concrete widget class"), *ResolvedClass->GetName()));
        return nullptr;
    }

    // A Class="..." or WidgetClassMap entry overrides the tag's class within its own family; it is not
    // a free choice. <Text Class=".../Button"> would build fine and then silently drop every text
    // attribute, so reject it here instead.
    if (const UClass* NativeClass = FXmlTagRegistry::NativeClassForTag(Node.Tag))
    {
        if (!ResolvedClass->IsChildOf(NativeClass))
        {
            ReportError(OutError, Node, FString::Printf(
                TEXT("%s is not a %s subclass; tag <%s> can only be built from that family"),
                *ResolvedClass->GetName(), *NativeClass->GetName(), *Node.Tag));
            return nullptr;
        }
    }

    return ResolvedClass;
}

UObject* FXmlBuilder::ResolveFontFamily(const FString& FamilyName, const FXmlBuildContext& Context)
{
    if (FamilyName.IsEmpty() || !Context.FontFamilyMap)
    {
        return nullptr;
    }

    const FString* AssetPath = Context.FontFamilyMap->Find(FamilyName);
    if (!AssetPath || AssetPath->IsEmpty())
    {
        return nullptr;
    }

    return LoadObject<UObject>(nullptr, **AssetPath);
}

void FXmlBuilder::ApplySlotAttributes(UPanelSlot* Slot, const FXmlWidgetDesc& Node, FString& OutError)
{
    if (!Slot)
    {
        return;
    }

    if (UVerticalBoxSlot* BoxSlot = Cast<UVerticalBoxSlot>(Slot))
    {
        ApplyPaddingAndAlignment(BoxSlot, Node);
        ApplyChildSize(BoxSlot, Node);
        return;
    }
    if (UHorizontalBoxSlot* BoxSlot = Cast<UHorizontalBoxSlot>(Slot))
    {
        ApplyPaddingAndAlignment(BoxSlot, Node);
        ApplyChildSize(BoxSlot, Node);
        return;
    }
    if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
    {
        ApplyCanvasSlot(CanvasSlot, Node);
        return;
    }
    if (UUniformGridSlot* GridSlot = Cast<UUniformGridSlot>(Slot))
    {
        ApplyUniformGridSlot(GridSlot, Node);
        return;
    }
    if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(Slot))
    {
        ApplyPaddingAndAlignment(OverlaySlot, Node);
        return;
    }
    if (UWrapBoxSlot* WrapSlot = Cast<UWrapBoxSlot>(Slot))
    {
        ApplyPaddingAndAlignment(WrapSlot, Node);
        return;
    }
    if (UScrollBoxSlot* ScrollSlot = Cast<UScrollBoxSlot>(Slot))
    {
        ApplyPaddingAndAlignment(ScrollSlot, Node);
        return;
    }
    if (USizeBoxSlot* SizeBoxSlot = Cast<USizeBoxSlot>(Slot))
    {
        ApplyPaddingAndAlignment(SizeBoxSlot, Node);
        return;
    }
    if (UBorderSlot* BorderSlot = Cast<UBorderSlot>(Slot))
    {
        ApplyPaddingAndAlignment(BorderSlot, Node);
        return;
    }
    if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(Slot))
    {
        ApplyPaddingAndAlignment(ButtonSlot, Node);
        return;
    }

    if (HasAnySlotAttribute(Node))
    {
        ReportError(OutError, Node, FString::Printf(
            TEXT("parent slot type %s does not support the slot attributes on this node"), *Slot->GetClass()->GetName()));
    }
}

void FXmlBuilder::ApplyWidgetAttributes(UWidget* Widget, const FXmlWidgetDesc& Node, const FXmlBuildContext& Context, FString& OutError)
{
    if (!Widget)
    {
        return;
    }

    // Every UWidget
    if (const FString* Value = Node.Find(TEXT("Visibility")))
    {
        ESlateVisibility Visibility;
        if (UmgXmlEnumValue(*Value, Visibility))
        {
            Widget->SetVisibility(Visibility);
        }
        else
        {
            ReportError(OutError, Node, FString::Printf(TEXT("Visibility \"%s\" is not a valid ESlateVisibility"), **Value));
        }
    }
    else if (const FString* VisibleValue = Node.Find(TEXT("Visible")))
    {
        bool bVisible = true;
        if (FXmlValue::Bool(*VisibleValue, bVisible))
        {
            Widget->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
        }
    }

    if (const FString* Value = Node.Find(TEXT("Opacity")))
    {
        float Opacity = 1.f;
        if (FXmlValue::Float(*Value, Opacity))
        {
            Widget->SetRenderOpacity(Opacity);
        }
    }
    if (const FString* Value = Node.Find(TEXT("ToolTip")))
    {
        Widget->SetToolTipText(FText::FromString(*Value));
    }
    if (const FString* Value = Node.Find(TEXT("Enabled")))
    {
        bool bEnabled = true;
        if (FXmlValue::Bool(*Value, bEnabled))
        {
            Widget->SetIsEnabled(bEnabled);
        }
    }

    if (UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
    {
        ApplyTextAttributes(TextBlock, Node, Context, OutError);
    }
    else if (UImage* Image = Cast<UImage>(Widget))
    {
        ApplyImageAttributes(Image, Node, OutError);
    }
    else if (UButton* Button = Cast<UButton>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("Color")))
        {
            FLinearColor Color;
            if (FXmlValue::Color(*Value, Color))
            {
                Button->SetBackgroundColor(Color);
            }
        }
        if (const FString* Value = Node.Find(TEXT("Text")))
        {
            ReportError(OutError, Node, TEXT("Button has no text of its own in native UMG; put a <Text> child inside it"));
        }
    }
    else if (UProgressBar* ProgressBar = Cast<UProgressBar>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("Percent")))
        {
            float Percent = 0.f;
            if (FXmlValue::Float(*Value, Percent))
            {
                ProgressBar->SetPercent(FMath::Clamp(Percent, 0.f, 1.f));
            }
        }
        if (const FString* Value = Node.Find(TEXT("FillColor")))
        {
            FLinearColor Color;
            if (FXmlValue::Color(*Value, Color))
            {
                ProgressBar->SetFillColorAndOpacity(Color);
            }
        }
    }
    else if (USpacer* Spacer = Cast<USpacer>(Widget))
    {
        // "Size" belongs to the slot (auto/fill), so a spacer's own extent uses SpacerSize.
        if (const FString* Value = Node.Find(TEXT("SpacerSize")))
        {
            FVector2D Size;
            float Uniform = 0.f;
            if (FXmlValue::Vector2D(*Value, Size))
            {
                Spacer->SetSize(Size);
            }
            else if (FXmlValue::Float(*Value, Uniform))
            {
                Spacer->SetSize(FVector2D(Uniform, Uniform));
            }
        }
    }
    else if (USizeBox* SizeBox = Cast<USizeBox>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("Width")))
        {
            float Width = 0.f;
            if (FXmlValue::Float(*Value, Width))
            {
                SizeBox->SetWidthOverride(Width);
            }
        }
        if (const FString* Value = Node.Find(TEXT("Height")))
        {
            float Height = 0.f;
            if (FXmlValue::Float(*Value, Height))
            {
                SizeBox->SetHeightOverride(Height);
            }
        }
        if (const FString* Value = Node.Find(TEXT("MinWidth")))
        {
            float MinWidth = 0.f;
            if (FXmlValue::Float(*Value, MinWidth))
            {
                SizeBox->SetMinDesiredWidth(MinWidth);
            }
        }
        if (const FString* Value = Node.Find(TEXT("MaxWidth")))
        {
            float MaxWidth = 0.f;
            if (FXmlValue::Float(*Value, MaxWidth))
            {
                SizeBox->SetMaxDesiredWidth(MaxWidth);
            }
        }
        if (const FString* Value = Node.Find(TEXT("MinHeight")))
        {
            float MinHeight = 0.f;
            if (FXmlValue::Float(*Value, MinHeight))
            {
                SizeBox->SetMinDesiredHeight(MinHeight);
            }
        }
        if (const FString* Value = Node.Find(TEXT("MaxHeight")))
        {
            float MaxHeight = 0.f;
            if (FXmlValue::Float(*Value, MaxHeight))
            {
                SizeBox->SetMaxDesiredHeight(MaxHeight);
            }
        }
    }
    else if (UScaleBox* ScaleBox = Cast<UScaleBox>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("Stretch")))
        {
            EStretch::Type Stretch;
            if (UmgXmlEnumValue(*Value, Stretch))
            {
                ScaleBox->SetStretch(Stretch);
            }
        }
        if (const FString* Value = Node.Find(TEXT("StretchDirection")))
        {
            EStretchDirection::Type Direction;
            if (UmgXmlEnumValue(*Value, Direction))
            {
                ScaleBox->SetStretchDirection(Direction);
            }
        }
    }
    else if (UBorder* Border = Cast<UBorder>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("BrushColor")))
        {
            FLinearColor Color;
            if (FXmlValue::Color(*Value, Color))
            {
                Border->SetBrushColor(Color);
            }
        }
        // Border keeps its own content inset separate from the slot padding applied by its parent.
        if (const FString* Value = Node.Find(TEXT("ContentPadding")))
        {
            FMargin Padding;
            if (FXmlValue::Margin(*Value, Padding))
            {
                Border->SetPadding(Padding);
            }
        }
        if (const FString* Value = Node.Find(TEXT("HAlign")))
        {
            EHorizontalAlignment Alignment;
            if (UmgXmlEnumValue(*Value, Alignment))
            {
                Border->SetHorizontalAlignment(Alignment);
            }
        }
        if (const FString* Value = Node.Find(TEXT("VAlign")))
        {
            EVerticalAlignment Alignment;
            if (UmgXmlEnumValue(*Value, Alignment))
            {
                Border->SetVerticalAlignment(Alignment);
            }
        }
    }
    else if (UScrollBox* ScrollBox = Cast<UScrollBox>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("Orientation")))
        {
            EOrientation Orientation;
            if (UmgXmlEnumValue(*Value, Orientation))
            {
                ScrollBox->SetOrientation(Orientation);
            }
        }
        if (const FString* Value = Node.Find(TEXT("ScrollBarVisibility")))
        {
            ESlateVisibility Visibility;
            if (UmgXmlEnumValue(*Value, Visibility))
            {
                ScrollBox->SetScrollBarVisibility(Visibility);
            }
        }
    }
    else if (UUniformGridPanel* Grid = Cast<UUniformGridPanel>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("SlotPadding")))
        {
            FMargin Padding;
            if (FXmlValue::Margin(*Value, Padding))
            {
                Grid->SetSlotPadding(Padding);
            }
        }
    }
    else if (UWrapBox* WrapBox = Cast<UWrapBox>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("InnerSlotPadding")))
        {
            FVector2D Padding;
            if (FXmlValue::Vector2D(*Value, Padding))
            {
                WrapBox->SetInnerSlotPadding(Padding);
            }
        }
    }
    else if (UMenuAnchor* MenuAnchor = Cast<UMenuAnchor>(Widget))
    {
        if (const FString* Value = Node.Find(TEXT("Placement")))
        {
            EMenuPlacement Placement;
            if (UmgXmlEnumValue(*Value, Placement))
            {
                MenuAnchor->SetPlacement(Placement);
            }
        }
    }

    // Event bindings: an attribute named after a multicast delegate on this widget class
    // (OnClicked, OnPressed, OnHovered, ...) declares a handler for that event.
    for (const TPair<FString, FString>& Pair : Node.Attributes)
    {
        if (!Pair.Key.StartsWith(TEXT("On"), ESearchCase::CaseSensitive))
        {
            continue;
        }

        const FName EventName(*Pair.Key);
        const FMulticastDelegateProperty* DelegateProperty = FindFProperty<FMulticastDelegateProperty>(Widget->GetClass(), EventName);
        if (!DelegateProperty)
        {
            ReportError(OutError, Node, FString::Printf(
                TEXT("\"%s\" is not a multicast delegate on %s; event attributes must be named exactly like the delegate"),
                *Pair.Key, *Widget->GetClass()->GetName()));
            continue;
        }

        if (Context.OutBindings)
        {
            // The binder resolves the widget through the skeleton class, so it has to be a variable.
            Widget->bIsVariable = true;
            Context.OutBindings->Add(FXmlWidgetBinding{ FName(*Node.Name), EventName, FName(*Pair.Value) });
        }
    }
}

UWidget* FXmlBuilder::BuildNode(UWidgetTree* WidgetTree, const FXmlWidgetDesc& Node, const FXmlBuildContext& Context, FString& OutError)
{
    if (!WidgetTree)
    {
        OutError += TEXT("BuildNode: no widget tree\n");
        return nullptr;
    }

    UClass* WidgetClass = ResolveWidgetClass(Node, Context, OutError);
    if (!WidgetClass)
    {
        return nullptr;
    }

    const FName WidgetName = Node.Name.IsEmpty() ? NAME_None : FName(*Node.Name);

    UWidget* Widget = nullptr;

    // Incremental rebake: adopt an existing widget with the same name and class instead of
    // constructing a new one, so Blueprint graph references to that widget survive the bake.
    if (Context.ReusableWidgets && !WidgetName.IsNone())
    {
        if (UWidget* const* Existing = Context.ReusableWidgets->Find(WidgetName))
        {
            if (*Existing && (*Existing)->GetClass() == WidgetClass)
            {
                Widget = *Existing;
                ResetToClassDefaults(Widget);
                Context.ReusableWidgets->Remove(WidgetName);
                if (Context.ReusedCount)
                {
                    ++(*Context.ReusedCount);
                }
            }
        }
    }

    if (!Widget)
    {
        Widget = WidgetTree->ConstructWidget<UWidget>(WidgetClass, WidgetName);
        if (Context.CreatedCount)
        {
            ++(*Context.CreatedCount);
        }
    }

    if (!Widget)
    {
        ReportError(OutError, Node, FString::Printf(TEXT("failed to construct %s"), *WidgetClass->GetName()));
        return nullptr;
    }

    ApplyWidgetAttributes(Widget, Node, Context, OutError);

    // Panels take any number of children; the slot lives on the child.
    if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
    {
        for (const FXmlWidgetDesc& ChildDesc : Node.Children)
        {
            UWidget* ChildWidget = BuildNode(WidgetTree, ChildDesc, Context, OutError);
            if (!ChildWidget)
            {
                return nullptr;
            }

            UPanelSlot* Slot = Panel->AddChild(ChildWidget);
            ApplySlotAttributes(Slot, ChildDesc, OutError);
        }
        return Widget;
    }

    if (Node.Children.Num() == 0)
    {
        return Widget;
    }

    // Single-child widgets (SizeBox, ScaleBox, Border, Button, ...).
    if (UContentWidget* ContentWidget = Cast<UContentWidget>(Widget))
    {
        if (Node.Children.Num() > 1)
        {
            ReportError(OutError, Node, FString::Printf(
                TEXT("%s accepts a single child but %d were given"), *WidgetClass->GetName(), Node.Children.Num()));
            return nullptr;
        }

        UWidget* ChildWidget = BuildNode(WidgetTree, Node.Children[0], Context, OutError);
        if (!ChildWidget)
        {
            return nullptr;
        }

        UPanelSlot* Slot = ContentWidget->AddChild(ChildWidget);
        ApplySlotAttributes(Slot, Node.Children[0], OutError);
        return Widget;
    }

    // Nested WBP: children fill its exposed named slots. The instance is deliberately left
    // uninitialized (ConstructWidget<UWidget> never calls Initialize), so SetContentForSlot records a
    // NamedSlotBinding into this asset instead of touching a live widget tree -- the same thing the
    // UMG designer does when you drop a widget into a nested WBP's named slot.
    if (UUserWidget* NestedWidget = Cast<UUserWidget>(Widget))
    {
        TArray<FName> AvailableSlots;
        NestedWidget->GetSlotNames(AvailableSlots);

        TSet<FName> FilledSlots;

        for (const FXmlWidgetDesc& ChildDesc : Node.Children)
        {
            const FString* SlotNameValue = ChildDesc.Find(TEXT("SlotName"));
            if (!SlotNameValue || SlotNameValue->IsEmpty())
            {
                ReportError(OutError, ChildDesc, FString::Printf(
                    TEXT("children of <UserWidget Name=\"%s\"> must carry SlotName: the slot to fill is never implied"),
                    *Node.Name));
                return nullptr;
            }

            const FName SlotName(**SlotNameValue);
            if (!AvailableSlots.Contains(SlotName))
            {
                ReportError(OutError, ChildDesc, FString::Printf(
                    TEXT("SlotName \"%s\" is not an exposed named slot of %s; available slots: %s"),
                    **SlotNameValue, *WidgetClass->GetName(), *JoinSlotNames(AvailableSlots)));
                return nullptr;
            }

            if (FilledSlots.Contains(SlotName))
            {
                ReportError(OutError, ChildDesc, FString::Printf(
                    TEXT("SlotName \"%s\" is filled twice; a named slot holds a single widget"), **SlotNameValue));
                return nullptr;
            }
            FilledSlots.Add(SlotName);

            UWidget* ChildWidget = BuildNode(WidgetTree, ChildDesc, Context, OutError);
            if (!ChildWidget)
            {
                return nullptr;
            }

            NestedWidget->SetContentForSlot(SlotName, ChildWidget);
            if (NestedWidget->GetContentForSlot(SlotName) != ChildWidget)
            {
                ReportError(OutError, ChildDesc, FString::Printf(
                    TEXT("the nested instance rejected the content for slot \"%s\""), **SlotNameValue));
                return nullptr;
            }
        }

        return Widget;
    }

    ReportError(OutError, Node, FString::Printf(
        TEXT("%s is a leaf widget and cannot have children; remove them or wrap them in a panel"),
        *WidgetClass->GetName()));
    return nullptr;
}

void FXmlBuilder::ResetToClassDefaults(UWidget* Widget)
{
    if (!Widget)
    {
        return;
    }

    UWidget* Defaults = Widget->GetClass()->GetDefaultObject<UWidget>();
    if (!Defaults || Defaults == Widget)
    {
        return;
    }

    const bool bWasVariable = Widget->bIsVariable;

    for (TFieldIterator<FProperty> It(Widget->GetClass()); It; ++It)
    {
        FProperty* Property = *It;
        if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated))
        {
            continue;
        }

        // The slot is rebuilt by the parent, and the variable flag belongs to the Blueprint, not the DSL.
        if (Property->GetFName() == GET_MEMBER_NAME_CHECKED(UWidget, bIsVariable) ||
            Property->GetFName() == GET_MEMBER_NAME_CHECKED(UWidget, Slot))
        {
            continue;
        }

        Property->CopyCompleteValue_InContainer(Widget, Defaults);
    }

    Widget->bIsVariable = bWasVariable;
}
