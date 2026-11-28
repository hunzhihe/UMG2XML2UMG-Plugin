#include "UmgXmlDslExporter.h"

#include "UMG2XML2UMG.h"
#include "UmgXmlSettings.h"
#include "UmgXmlTagRegistry.h"
#include "UmgXmlValue.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ContentWidget.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/MenuAnchor.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Widget.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "DesktopPlatformModule.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_Event.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"

#define LOCTEXT_NAMESPACE "UmgXmlExporter"

namespace
{
    using FAttributeList = TArray<TPair<FString, FString>>;

    /** Widget name -> (delegate name, handler function name), read from the event graph. */
    using FEventBindingMap = TMap<FName, TArray<TPair<FName, FName>>>;

    FEventBindingMap CollectEventBindings(const UWidgetBlueprint* Blueprint)
    {
        FEventBindingMap Result;
        if (!Blueprint)
        {
            return Result;
        }

        for (const UEdGraph* Graph : Blueprint->UbergraphPages)
        {
            if (!Graph)
            {
                continue;
            }

            for (const UEdGraphNode* GraphNode : Graph->Nodes)
            {
                const UK2Node_ComponentBoundEvent* BoundEvent = Cast<UK2Node_ComponentBoundEvent>(GraphNode);
                if (!BoundEvent)
                {
                    continue;
                }

                const FName WidgetName = BoundEvent->ComponentPropertyName;
                const FName EventName = BoundEvent->DelegatePropertyName;
                if (WidgetName.IsNone() || EventName.IsNone())
                {
                    continue;
                }

                Result.FindOrAdd(WidgetName).Add(TPair<FName, FName>(EventName, BoundEvent->GetFunctionName()));
            }
        }

        return Result;
    }

    constexpr int32 IndentWidth = 2;

    FString EscapeAttribute(const FString& In)
    {
        FString Result = In;
        Result.ReplaceInline(TEXT("&"), TEXT("&amp;"));
        Result.ReplaceInline(TEXT("<"), TEXT("&lt;"));
        Result.ReplaceInline(TEXT(">"), TEXT("&gt;"));
        Result.ReplaceInline(TEXT("\""), TEXT("&quot;"));
        Result.ReplaceInline(TEXT("\r"), TEXT("&#13;"));
        Result.ReplaceInline(TEXT("\n"), TEXT("&#10;"));
        return Result;
    }

    void Add(FAttributeList& OutAttributes, const TCHAR* Key, const FString& Value)
    {
        // Duplicate keys would produce invalid XML and silently drop data on re-bake.
        for (const TPair<FString, FString>& Existing : OutAttributes)
        {
            if (Existing.Key.Equals(Key, ESearchCase::IgnoreCase))
            {
                UE_LOG(LogUmgXml, Warning,
                    TEXT("attribute '%s' was already written for this node; the second value '%s' is dropped"),
                    Key, *Value);
                return;
            }
        }
        OutAttributes.Emplace(Key, Value);
    }

    bool IsWhite(const FLinearColor& Color)
    {
        return Color.Equals(FLinearColor::White, 0.001f);
    }

    template <typename TSlotType>
    void GatherPadding(const TSlotType* Slot, FAttributeList& OutAttributes)
    {
        const FMargin Padding = Slot->GetPadding();
        const TSlotType* Defaults = Slot->GetClass()->GetDefaultObject<TSlotType>();

        // Slot classes have non-zero defaults (UButtonSlot is 4,2), so compare against the CDO
        // instead of zero or every export would re-state the engine default.
        if (Defaults && Padding == Defaults->GetPadding())
        {
            return;
        }
        if (!Padding.Left && !Padding.Top && !Padding.Right && !Padding.Bottom)
        {
            return;
        }
        Add(OutAttributes, TEXT("Padding"), FXmlValue::MarginToString(Padding));
    }

    template <typename TSlotType>
    void GatherAlignment(const TSlotType* Slot, FAttributeList& OutAttributes)
    {
        const TSlotType* Defaults = Slot->GetClass()->GetDefaultObject<TSlotType>();
        const EHorizontalAlignment DefaultHorizontal = Defaults ? Defaults->GetHorizontalAlignment() : HAlign_Fill;
        const EVerticalAlignment DefaultVertical = Defaults ? Defaults->GetVerticalAlignment() : VAlign_Fill;

        const EHorizontalAlignment Horizontal = Slot->GetHorizontalAlignment();
        if (Horizontal != DefaultHorizontal)
        {
            Add(OutAttributes, TEXT("HAlign"), UmgXmlEnumName<EHorizontalAlignment>(Horizontal));
        }

        const EVerticalAlignment Vertical = Slot->GetVerticalAlignment();
        if (Vertical != DefaultVertical)
        {
            Add(OutAttributes, TEXT("VAlign"), UmgXmlEnumName<EVerticalAlignment>(Vertical));
        }
    }

    template <typename TSlotType>
    void GatherChildSize(const TSlotType* Slot, FAttributeList& OutAttributes)
    {
        const FSlateChildSize Size = Slot->GetSize();
        const TSlotType* Defaults = Slot->GetClass()->GetDefaultObject<TSlotType>();
        const FSlateChildSize DefaultSize = Defaults ? Defaults->GetSize() : FSlateChildSize(ESlateSizeRule::Automatic);

        if (Size.SizeRule == ESlateSizeRule::Automatic)
        {
            return;
        }
        if (Size.SizeRule == DefaultSize.SizeRule && FMath::IsNearlyEqual(Size.Value, DefaultSize.Value))
        {
            return;
        }

        Add(OutAttributes, TEXT("Size"), FMath::IsNearlyEqual(Size.Value, 1.f)
            ? TEXT("fill")
            : FString::Printf(TEXT("fill:%s"), *FXmlValue::FloatToString(Size.Value)));
    }

    /** UTextLayoutWidget keeps Justification protected and exposes no getter, so read it reflectively. */
    ETextJustify::Type GetTextJustification(const UTextBlock* TextBlock)
    {
        if (const FByteProperty* JustificationProperty = FindFProperty<FByteProperty>(UTextLayoutWidget::StaticClass(), TEXT("Justification")))
        {
            return static_cast<ETextJustify::Type>(JustificationProperty->GetPropertyValue_InContainer(TextBlock));
        }
        return ETextJustify::Left;
    }

    /** Fonts are exported as the Figma family name, so bake can resolve them again through FontFamilyMap. */
    FString FindFontFamilyName(const UObject* FontObject)
    {
        if (!FontObject)
        {
            return FString();
        }

        for (const TPair<FString, FString>& Pair : GetDefault<UUmgXmlSettings>()->FontFamilyMap)
        {
            if (const UObject* MappedFont = LoadObject<UObject>(nullptr, *Pair.Value))
            {
                if (MappedFont == FontObject)
                {
                    return Pair.Key;
                }
            }
        }
        return FString();
    }

    void GatherWidgetAttributes(const UWidget* Widget, FAttributeList& OutAttributes)
    {
        // Defaults come from the widget's own class, so a host subclass' defaults are respected and
        // engine defaults (e.g. SelfHitTestInvisible on layout panels) never leak into the DSL.
        const UWidget* WidgetDefaults = Widget->GetClass()->GetDefaultObject<UWidget>();
        if (!WidgetDefaults)
        {
            WidgetDefaults = GetDefault<UWidget>();
        }

        if (Widget->GetVisibility() != WidgetDefaults->GetVisibility())
        {
            Add(OutAttributes, TEXT("Visibility"), UmgXmlEnumName<ESlateVisibility>(Widget->GetVisibility()));
        }
        if (!FMath::IsNearlyEqual(Widget->GetRenderOpacity(), WidgetDefaults->GetRenderOpacity()))
        {
            Add(OutAttributes, TEXT("Opacity"), FXmlValue::FloatToString(Widget->GetRenderOpacity()));
        }
        if (Widget->GetIsEnabled() != WidgetDefaults->GetIsEnabled())
        {
            Add(OutAttributes, TEXT("Enabled"), Widget->GetIsEnabled() ? TEXT("true") : TEXT("false"));
        }
        if (!Widget->GetToolTipText().EqualTo(WidgetDefaults->GetToolTipText()))
        {
            Add(OutAttributes, TEXT("ToolTip"), Widget->GetToolTipText().ToString());
        }

        if (const UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
        {
            const FString Text = TextBlock->GetText().ToString();
            if (!Text.IsEmpty())
            {
                Add(OutAttributes, TEXT("Text"), Text);
            }

            const UTextBlock* TextDefaults = TextBlock->GetClass()->GetDefaultObject<UTextBlock>();
            const FSlateFontInfo Font = TextBlock->GetFont();
            const FSlateFontInfo DefaultFont = TextDefaults->GetFont();
            if (Font.Size != DefaultFont.Size)
            {
                Add(OutAttributes, TEXT("FontSize"), FString::FromInt(Font.Size));
            }
            if (const FString FamilyName = FindFontFamilyName(Font.FontObject); !FamilyName.IsEmpty())
            {
                Add(OutAttributes, TEXT("FontFamily"), FamilyName);
            }

            const FLinearColor Color = TextBlock->GetColorAndOpacity().GetSpecifiedColor();
            if (!Color.Equals(TextDefaults->GetColorAndOpacity().GetSpecifiedColor(), 0.001f))
            {
                Add(OutAttributes, TEXT("Color"), FXmlValue::ColorToString(Color));
            }
            const ETextJustify::Type Justification = GetTextJustification(TextBlock);
            if (Justification != GetTextJustification(TextDefaults))
            {
                Add(OutAttributes, TEXT("Justification"), UmgXmlEnumName<ETextJustify::Type>(Justification));
            }
            if (TextBlock->GetWrapTextAt() > 0.f)
            {
                Add(OutAttributes, TEXT("WrapTextAt"), FXmlValue::FloatToString(TextBlock->GetWrapTextAt()));
            }

            const FLinearColor ShadowColor = TextBlock->GetShadowColorAndOpacity();
            if (!ShadowColor.Equals(TextDefaults->GetShadowColorAndOpacity(), 0.001f))
            {
                Add(OutAttributes, TEXT("ShadowColor"), FXmlValue::ColorToString(ShadowColor));
            }
            const FVector2D ShadowOffset = TextBlock->GetShadowOffset();
            if (!ShadowOffset.Equals(TextDefaults->GetShadowOffset(), 0.01f))
            {
                Add(OutAttributes, TEXT("ShadowOffset"), FXmlValue::Vector2DToString(ShadowOffset));
            }
        }
        else if (const UImage* Image = Cast<UImage>(Widget))
        {
            const FSlateBrush& Brush = Image->GetBrush();
            if (const UObject* Resource = Brush.GetResourceObject())
            {
                Add(OutAttributes, TEXT("Texture"), Resource->GetPathName());
            }
            if (Brush.DrawAs != ESlateBrushDrawType::Image)
            {
                Add(OutAttributes, TEXT("DrawAs"), UmgXmlEnumName<ESlateBrushDrawType::Type>(Brush.DrawAs));
            }
            if (Brush.Margin.Left || Brush.Margin.Top || Brush.Margin.Right || Brush.Margin.Bottom)
            {
                Add(OutAttributes, TEXT("BrushMargin"), FXmlValue::MarginToString(Brush.Margin));
            }
            if (!Brush.ImageSize.IsZero())
            {
                Add(OutAttributes, TEXT("DesiredSize"), FXmlValue::Vector2DToString(Brush.ImageSize));
            }
            if (!IsWhite(Image->GetColorAndOpacity()))
            {
                Add(OutAttributes, TEXT("Color"), FXmlValue::ColorToString(Image->GetColorAndOpacity()));
            }
        }
        else if (const UButton* Button = Cast<UButton>(Widget))
        {
            if (!IsWhite(Button->GetBackgroundColor()))
            {
                Add(OutAttributes, TEXT("Color"), FXmlValue::ColorToString(Button->GetBackgroundColor()));
            }
        }
        else if (const UProgressBar* ProgressBar = Cast<UProgressBar>(Widget))
        {
            if (!FMath::IsNearlyZero(ProgressBar->GetPercent()))
            {
                Add(OutAttributes, TEXT("Percent"), FXmlValue::FloatToString(ProgressBar->GetPercent()));
            }
            const FLinearColor FillColor = ProgressBar->GetFillColorAndOpacity();
            if (!IsWhite(FillColor))
            {
                Add(OutAttributes, TEXT("FillColor"), FXmlValue::ColorToString(FillColor));
            }
        }
        else if (const USpacer* Spacer = Cast<USpacer>(Widget))
        {
            const FVector2D Size = Spacer->GetSize();
            if (!Size.IsZero())
            {
                Add(OutAttributes, TEXT("SpacerSize"), FXmlValue::Vector2DToString(Size));
            }
        }
        else if (const USizeBox* SizeBox = Cast<USizeBox>(Widget))
        {
            if (SizeBox->IsWidthOverride())
            {
                Add(OutAttributes, TEXT("Width"), FXmlValue::FloatToString(SizeBox->GetWidthOverride()));
            }
            if (SizeBox->IsHeightOverride())
            {
                Add(OutAttributes, TEXT("Height"), FXmlValue::FloatToString(SizeBox->GetHeightOverride()));
            }
            if (SizeBox->IsMinDesiredWidthOverride())
            {
                Add(OutAttributes, TEXT("MinWidth"), FXmlValue::FloatToString(SizeBox->GetMinDesiredWidth()));
            }
            if (SizeBox->IsMaxDesiredWidthOverride())
            {
                Add(OutAttributes, TEXT("MaxWidth"), FXmlValue::FloatToString(SizeBox->GetMaxDesiredWidth()));
            }
            if (SizeBox->IsMinDesiredHeightOverride())
            {
                Add(OutAttributes, TEXT("MinHeight"), FXmlValue::FloatToString(SizeBox->GetMinDesiredHeight()));
            }
            if (SizeBox->IsMaxDesiredHeightOverride())
            {
                Add(OutAttributes, TEXT("MaxHeight"), FXmlValue::FloatToString(SizeBox->GetMaxDesiredHeight()));
            }
        }
        else if (const UScaleBox* ScaleBox = Cast<UScaleBox>(Widget))
        {
            if (ScaleBox->GetStretch() != EStretch::ScaleToFit)
            {
                Add(OutAttributes, TEXT("Stretch"), UmgXmlEnumName<EStretch::Type>(ScaleBox->GetStretch()));
            }
            if (ScaleBox->GetStretchDirection() != EStretchDirection::Both)
            {
                Add(OutAttributes, TEXT("StretchDirection"), UmgXmlEnumName<EStretchDirection::Type>(ScaleBox->GetStretchDirection()));
            }
        }
        else if (const UBorder* Border = Cast<UBorder>(Widget))
        {
            if (!IsWhite(Border->GetBrushColor()))
            {
                Add(OutAttributes, TEXT("BrushColor"), FXmlValue::ColorToString(Border->GetBrushColor()));
            }
            const FMargin Padding = Border->GetPadding();
            const UBorder* BorderDefaults = Border->GetClass()->GetDefaultObject<UBorder>();
            if (!BorderDefaults || Padding != BorderDefaults->GetPadding())
            {
                Add(OutAttributes, TEXT("ContentPadding"), FXmlValue::MarginToString(Padding));
            }
            if (const EHorizontalAlignment Horizontal = Border->GetHorizontalAlignment(); Horizontal != HAlign_Fill)
            {
                Add(OutAttributes, TEXT("HAlign"), UmgXmlEnumName<EHorizontalAlignment>(Horizontal));
            }
            if (const EVerticalAlignment Vertical = Border->GetVerticalAlignment(); Vertical != VAlign_Fill)
            {
                Add(OutAttributes, TEXT("VAlign"), UmgXmlEnumName<EVerticalAlignment>(Vertical));
            }
        }
        else if (const UScrollBox* ScrollBox = Cast<UScrollBox>(Widget))
        {
            if (ScrollBox->GetOrientation() != Orient_Vertical)
            {
                Add(OutAttributes, TEXT("Orientation"), UmgXmlEnumName<EOrientation>(ScrollBox->GetOrientation()));
            }
            if (ScrollBox->GetScrollBarVisibility() != ESlateVisibility::Visible)
            {
                Add(OutAttributes, TEXT("ScrollBarVisibility"), UmgXmlEnumName<ESlateVisibility>(ScrollBox->GetScrollBarVisibility()));
            }
        }
        else if (const UUniformGridPanel* Grid = Cast<UUniformGridPanel>(Widget))
        {
            const FMargin Padding = Grid->GetSlotPadding();
            if (Padding.Left || Padding.Top || Padding.Right || Padding.Bottom)
            {
                Add(OutAttributes, TEXT("SlotPadding"), FXmlValue::MarginToString(Padding));
            }
        }
        else if (const UWrapBox* WrapBox = Cast<UWrapBox>(Widget))
        {
            const FVector2D Padding = WrapBox->GetInnerSlotPadding();
            if (!Padding.IsZero())
            {
                Add(OutAttributes, TEXT("InnerSlotPadding"), FXmlValue::Vector2DToString(Padding));
            }
        }
        else if (const UMenuAnchor* MenuAnchor = Cast<UMenuAnchor>(Widget))
        {
            const EMenuPlacement Placement = MenuAnchor->GetPlacement();
            if (Placement != MenuPlacement_BelowAnchor)
            {
                Add(OutAttributes, TEXT("Placement"), UmgXmlEnumName<EMenuPlacement>(Placement));
            }
        }
    }

    void GatherSlotAttributes(const UWidget* Widget, FAttributeList& OutAttributes)
    {
        const UPanelSlot* Slot = Widget->Slot;
        if (!Slot)
        {
            return;
        }

        if (const UVerticalBoxSlot* BoxSlot = Cast<UVerticalBoxSlot>(Slot))
        {
            GatherPadding(BoxSlot, OutAttributes);
            GatherAlignment(BoxSlot, OutAttributes);
            GatherChildSize(BoxSlot, OutAttributes);
            return;
        }
        if (const UHorizontalBoxSlot* BoxSlot = Cast<UHorizontalBoxSlot>(Slot))
        {
            GatherPadding(BoxSlot, OutAttributes);
            GatherAlignment(BoxSlot, OutAttributes);
            GatherChildSize(BoxSlot, OutAttributes);
            return;
        }
        if (const UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
        {
            const FVector2D Position = CanvasSlot->GetPosition();
            if (!Position.IsZero())
            {
                Add(OutAttributes, TEXT("Position"), FXmlValue::Vector2DToString(Position));
            }
            const FVector2D Size = CanvasSlot->GetSize();
            if (!Size.Equals(FVector2D(100.f, 100.f), 0.01f))
            {
                Add(OutAttributes, TEXT("Size"), FXmlValue::Vector2DToString(Size));
            }
            const FAnchors Anchors = CanvasSlot->GetAnchors();
            if (Anchors.Minimum.X != 0.f || Anchors.Minimum.Y != 0.f || Anchors.Maximum.X != 0.f || Anchors.Maximum.Y != 0.f)
            {
                Add(OutAttributes, TEXT("Anchors"), FString::Printf(TEXT("%s,%s,%s,%s"),
                    *FXmlValue::FloatToString(Anchors.Minimum.X), *FXmlValue::FloatToString(Anchors.Minimum.Y),
                    *FXmlValue::FloatToString(Anchors.Maximum.X), *FXmlValue::FloatToString(Anchors.Maximum.Y)));
            }
            const FVector2D Alignment = CanvasSlot->GetAlignment();
            if (!Alignment.IsZero())
            {
                Add(OutAttributes, TEXT("Alignment"), FXmlValue::Vector2DToString(Alignment));
            }
            if (CanvasSlot->GetAutoSize())
            {
                Add(OutAttributes, TEXT("AutoSize"), TEXT("true"));
            }
            if (CanvasSlot->GetZOrder() != 0)
            {
                Add(OutAttributes, TEXT("ZOrder"), FString::FromInt(CanvasSlot->GetZOrder()));
            }
            return;
        }
        if (const UUniformGridSlot* GridSlot = Cast<UUniformGridSlot>(Slot))
        {
            if (GridSlot->GetRow() != 0)
            {
                Add(OutAttributes, TEXT("Row"), FString::FromInt(GridSlot->GetRow()));
            }
            if (GridSlot->GetColumn() != 0)
            {
                Add(OutAttributes, TEXT("Column"), FString::FromInt(GridSlot->GetColumn()));
            }
            GatherAlignment(GridSlot, OutAttributes);
            return;
        }
        if (const UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(Slot))
        {
            GatherPadding(OverlaySlot, OutAttributes);
            GatherAlignment(OverlaySlot, OutAttributes);
            return;
        }
        if (const UWrapBoxSlot* WrapSlot = Cast<UWrapBoxSlot>(Slot))
        {
            GatherPadding(WrapSlot, OutAttributes);
            GatherAlignment(WrapSlot, OutAttributes);
            return;
        }
        if (const UScrollBoxSlot* ScrollSlot = Cast<UScrollBoxSlot>(Slot))
        {
            GatherPadding(ScrollSlot, OutAttributes);
            GatherAlignment(ScrollSlot, OutAttributes);
            return;
        }
        if (const USizeBoxSlot* SizeBoxSlot = Cast<USizeBoxSlot>(Slot))
        {
            GatherPadding(SizeBoxSlot, OutAttributes);
            GatherAlignment(SizeBoxSlot, OutAttributes);
            return;
        }
        if (const UButtonSlot* ButtonSlot = Cast<UButtonSlot>(Slot))
        {
            GatherPadding(ButtonSlot, OutAttributes);
            GatherAlignment(ButtonSlot, OutAttributes);
            return;
        }
        if (Cast<UBorderSlot>(Slot) != nullptr)
        {
            // UBorder mirrors its own padding/alignment onto UBorderSlot, and both are already
            // exported on the Border node (ContentPadding/HAlign/VAlign); repeating them on the
            // child would apply them twice on the way back in.
            return;
        }
    }

    void GatherChildren(const UWidget* Widget, TArray<const UWidget*>& OutChildren)
    {
        if (const UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
        {
            for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
            {
                if (const UWidget* Child = Panel->GetChildAt(Index))
                {
                    OutChildren.Add(Child);
                }
            }
            return;
        }

        if (const UContentWidget* ContentWidget = Cast<UContentWidget>(Widget))
        {
            if (const UWidget* Child = ContentWidget->GetContent())
            {
                OutChildren.Add(Child);
            }
        }
    }

    FString BuildNodeXml(const UWidget* Widget, int32 Depth, const FAttributeList& ExtraAttributes,
        const FEventBindingMap& EventBindings, FString& OutError)
    {
        FString Tag;
        FString ExplicitClass;

        if (const UUserWidget* UserWidget = Cast<UUserWidget>(Widget))
        {
            Tag = TEXT("UserWidget");
            ExplicitClass = UserWidget->GetClass()->GetPathName();
        }
        else
        {
            Tag = FXmlTagRegistry::TagForClass(Widget->GetClass());
            if (Tag.IsEmpty())
            {
                OutError += FString::Printf(
                    TEXT("widget \"%s\" of class %s has no DSL tag; add the class to the tag table or give it an explicit Class\n"),
                    *Widget->GetName(), *Widget->GetClass()->GetName());
                return FString();
            }

            if (Widget->GetClass() != FXmlTagRegistry::NativeClassForTag(Tag))
            {
                ExplicitClass = Widget->GetClass()->GetPathName();
            }
        }

        FAttributeList Attributes;
        Add(Attributes, TEXT("Name"), Widget->GetName());
        if (!ExplicitClass.IsEmpty())
        {
            Add(Attributes, TEXT("Class"), ExplicitClass);
        }
        Attributes.Append(ExtraAttributes);
        GatherWidgetAttributes(Widget, Attributes);

        // Event handlers live in the event graph, keyed by widget name, and surface as On<Delegate>
        // attributes so a rebake re-wires exactly the same set.
        if (const TArray<TPair<FName, FName>>* WidgetBindings = EventBindings.Find(Widget->GetFName()))
        {
            for (const TPair<FName, FName>& Binding : *WidgetBindings)
            {
                Add(Attributes, *Binding.Key.ToString(), Binding.Value.ToString());
            }
        }

        GatherSlotAttributes(Widget, Attributes);

        FString AttributeText;
        for (const TPair<FString, FString>& Pair : Attributes)
        {
            AttributeText += FString::Printf(TEXT(" %s=\"%s\""), *Pair.Key, *EscapeAttribute(Pair.Value));
        }

        const FString Indent = FString::ChrN(Depth * IndentWidth, TEXT(' '));

        TArray<const UWidget*> Children;
        GatherChildren(Widget, Children);

        // A nested WBP keeps its named-slot contents on the instance (as NamedSlotBindings) rather
        // than in this widget tree, so they have to be collected separately and tagged with SlotName.
        TArray<TPair<const UWidget*, FAttributeList>> SlotChildren;
        if (const UUserWidget* NestedWidget = Cast<UUserWidget>(Widget))
        {
            TArray<FName> SlotNames;
            NestedWidget->GetSlotNames(SlotNames);

            for (const FName& SlotName : SlotNames)
            {
                if (const UWidget* SlotContent = NestedWidget->GetContentForSlot(SlotName))
                {
                    FAttributeList SlotAttributes;
                    Add(SlotAttributes, TEXT("SlotName"), SlotName.ToString());
                    SlotChildren.Emplace(SlotContent, SlotAttributes);
                }
            }
        }

        if (Children.Num() == 0 && SlotChildren.Num() == 0)
        {
            return FString::Printf(TEXT("%s<%s%s/>\n"), *Indent, *Tag, *AttributeText);
        }

        FString Result = FString::Printf(TEXT("%s<%s%s>\n"), *Indent, *Tag, *AttributeText);
        for (const UWidget* Child : Children)
        {
            Result += BuildNodeXml(Child, Depth + 1, FAttributeList(), EventBindings, OutError);
        }
        for (const TPair<const UWidget*, FAttributeList>& SlotChild : SlotChildren)
        {
            Result += BuildNodeXml(SlotChild.Key, Depth + 1, SlotChild.Value, EventBindings, OutError);
        }
        Result += FString::Printf(TEXT("%s</%s>\n"), *Indent, *Tag);
        return Result;
    }
}

bool FXmlDslExporter::ExportBlueprintToString(UWidgetBlueprint* Blueprint, FString& OutXml, FString& OutError)
{
    if (!Blueprint || !Blueprint->WidgetTree)
    {
        OutError = TEXT("the widget blueprint has no widget tree");
        return false;
    }

    const UWidget* RootWidget = Blueprint->WidgetTree->RootWidget;
    if (!RootWidget)
    {
        OutError = FString::Printf(TEXT("%s has an empty widget tree"), *Blueprint->GetName());
        return false;
    }

    FAttributeList RootAttributes;
    if (Blueprint->ParentClass && Blueprint->ParentClass != UUserWidget::StaticClass())
    {
        Add(RootAttributes, TEXT("ParentClass"), Blueprint->ParentClass->GetPathName());
    }

    const FEventBindingMap EventBindings = CollectEventBindings(Blueprint);
    FString Body = BuildNodeXml(RootWidget, 0, RootAttributes, EventBindings, OutError);
    if (Body.IsEmpty())
    {
        return false;
    }

    OutXml = TEXT("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n") + Body;
    return true;
}

bool FXmlDslExporter::ExportBlueprintToFile(UWidgetBlueprint* Blueprint, const FString& OutFilePath, FString& OutError)
{
    FString Xml;
    if (!ExportBlueprintToString(Blueprint, Xml, OutError))
    {
        return false;
    }

    if (!FFileHelper::SaveStringToFile(Xml, *OutFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        OutError = FString::Printf(TEXT("failed to write the DSL file: %s"), *OutFilePath);
        return false;
    }

    return true;
}

bool FXmlDslExporter::ExportAssetToFile(const FString& AssetPath, const FString& OutFilePath, FString& OutError)
{
    FString ObjectPath = AssetPath;
    if (!ObjectPath.Contains(TEXT(".")))
    {
        ObjectPath = FString::Printf(TEXT("%s.%s"), *AssetPath, *FPaths::GetBaseFilename(AssetPath));
    }

    UWidgetBlueprint* Blueprint = LoadObject<UWidgetBlueprint>(nullptr, *ObjectPath);
    if (!Blueprint)
    {
        OutError = FString::Printf(TEXT("could not load the widget blueprint: %s"), *AssetPath);
        return false;
    }

    return ExportBlueprintToFile(Blueprint, OutFilePath, OutError);
}

bool FXmlDslExporter::ExportFromDialog()
{
    IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
    if (!DesktopPlatform)
    {
        FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("NoDesktopPlatform", "UMG2XML2UMG：无法获取桌面平台模块"));
        return false;
    }

    TArray<FString> SelectedFiles;
    const bool bPicked = DesktopPlatform->OpenFileDialog(
        nullptr,
        TEXT("选择控件蓝图资产"),
        FPaths::ProjectContentDir(),
        TEXT(""),
        TEXT("控件蓝图|*.uasset|所有文件|*.*"),
        EFileDialogFlags::None,
        SelectedFiles);

    if (!bPicked || SelectedFiles.Num() == 0)
    {
        return false;
    }

    FString PackageName;
    if (!FPackageName::TryConvertFilenameToLongPackageName(SelectedFiles[0], PackageName))
    {
        FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("NotProjectAsset", "UMG2XML2UMG：该文件不在项目的 Content 目录内"));
        return false;
    }

    const FString OutFile = FPaths::ChangeExtension(SelectedFiles[0], TEXT("xml"));

    FString OutError;
    if (!ExportAssetToFile(PackageName, OutFile, OutError))
    {
        UE_LOG(LogUmgXml, Error, TEXT("Export failed: %s"), *OutError);
        FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
            LOCTEXT("ExportFailed", "UMG2XML2UMG：导出失败\n{0}"), FText::FromString(OutError)));
        return false;
    }

    UE_LOG(LogUmgXml, Log, TEXT("Exported %s -> %s"), *PackageName, *OutFile);
    FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
        LOCTEXT("ExportSucceeded", "UMG2XML2UMG：导出完成\n{0}\n-> {1}"),
        FText::FromString(PackageName), FText::FromString(OutFile)));
    return true;
}

#undef LOCTEXT_NAMESPACE
