#pragma once

#include "CoreMinimal.h"
#include "UmgXmlTypes.h"

class UWidget;
class UWidgetTree;
class UPanelSlot;

/** Optional project overrides and incremental-rebake state. With everything empty the builder only
 *  ever constructs engine-native UMG classes, which is what keeps a round trip class-preserving. */
struct FXmlBuildContext
{
    const TMap<FString, FString>* WidgetClassMap = nullptr;
    const TMap<FString, FString>* FontFamilyMap = nullptr;

    /** Incremental rebake: existing widgets to reuse instead of reconstructing, keyed by widget name.
     *  Each entry is consumed when matched. A widget is only reused when its class matches the resolved
     *  class exactly, and it is reset to class defaults first so the DSL stays the single source of
     *  truth. Reusing the instance keeps Blueprint graph references to that widget alive. */
    TMap<FName, UWidget*>* ReusableWidgets = nullptr;

    /** Optional counters, for logging. */
    int32* ReusedCount = nullptr;
    int32* CreatedCount = nullptr;

    /** Accumulates event bindings declared on nodes (attributes naming a multicast delegate).
     *  Attaching a widget to an event also marks it as a Blueprint variable, which is what puts it
     *  on the skeleton class where the binder looks it up. */
    TArray<FXmlWidgetBinding>* OutBindings = nullptr;
};

/**
 * DSL -> live UMG widget tree.
 *
 * Class resolution order (first hit wins):
 *   1. the node's Class="..." attribute (host subclasses, nested WBP references)
 *   2. FXmlBuildContext::WidgetClassMap[tag] (project override)
 *   3. FXmlTagRegistry (engine-native class)
 *
 * There is no plugin-owned fallback: an unknown tag fails the build instead of silently producing a
 * private class, which is exactly the failure mode UMG2XML2UMG exists to avoid.
 */
class UMG2XML2UMG_API FXmlBuilder
{
public:
    static UWidget* BuildNode(UWidgetTree* WidgetTree, const FXmlWidgetDesc& Node, const FXmlBuildContext& Context, FString& OutError);

    /** Resolves the class a node will be built from, without constructing anything. The baker calls
     *  this before touching an existing asset so a bad tag cannot leave a half-rebuilt WBP. */
    static UClass* ResolveWidgetClass(const FXmlWidgetDesc& Node, const FXmlBuildContext& Context, FString& OutError);

    /** Non-structural attributes only; called by BuildNode before children are attached. */
    static void ApplyWidgetAttributes(UWidget* Widget, const FXmlWidgetDesc& Node, const FXmlBuildContext& Context, FString& OutError);

    /** Panel/content slot attributes (Padding, HAlign, VAlign, Size, canvas geometry, ...). */
    static void ApplySlotAttributes(UPanelSlot* Slot, const FXmlWidgetDesc& Node, FString& OutError);

    /** Font asset for a Figma family name, or null when the name is not mapped. */
    static UObject* ResolveFontFamily(const FString& FamilyName, const FXmlBuildContext& Context);

    /** Copies serialized properties from the class CDO, keeping the "is variable" flag and the slot
     *  pointer. Used before reusing a widget so values from the previous bake do not linger. */
    static void ResetToClassDefaults(UWidget* Widget);
};
