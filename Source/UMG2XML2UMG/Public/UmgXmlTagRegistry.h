#pragma once

#include "CoreMinimal.h"

class UWidget;

/** One row of the tag table: a DSL tag and the engine-native UMG class it always maps to. */
struct FXmlTagInfo
{
    FString Tag;
    UClass* NativeClass = nullptr;

    /** False for input-only aliases (e.g. the XmlUI root alias) that must never be emitted. */
    bool bExportable = true;

    /** Header a generated C++ binding needs for this class; null for aliases. */
    const TCHAR* IncludePath = nullptr;
};

/**
 * tag <-> native class, the single table read by BOTH directions.
 *
 * This is the whole point of the plugin: builder fallback and exporter lookup can never disagree
 * about which class a tag means, because there is only one table. Nothing here is a plugin-owned
 * UWidget subclass, so a WBP -> DSL -> WBP round trip always lands back on the same engine class.
 */
class UMG2XML2UMG_API FXmlTagRegistry
{
public:
    static const TArray<FXmlTagInfo>& All();

    /** Null for unknown tags. Case-insensitive. */
    static UClass* NativeClassForTag(const FString& Tag);

    /** Most-derived native tag for a class (a host subclass still resolves to its native base).
     *  Empty when no table entry matches. */
    static FString TagForClass(const UClass* WidgetClass);

    /** Header that declares the tag's native class, for generated C++ bindings. */
    static const TCHAR* IncludePathForTag(const FString& Tag);

    /** Debug helper: "Vertical, Horizontal, Text, ..." */
    static FString DescribeTags();
};
