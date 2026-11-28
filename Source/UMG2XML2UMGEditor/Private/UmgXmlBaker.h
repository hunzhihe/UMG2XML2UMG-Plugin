#pragma once

#include "CoreMinimal.h"

class UWidgetBlueprint;

enum class EXmlBakeMode : uint8
{
    /** Refuse to touch an existing asset. */
    CreateOnly,

    /** Rebuild an existing asset in place, reusing every widget whose name and class still match.
     *  The asset keeps its identity, so references to it (other WBPs, C++ properties) stay valid;
     *  reused widgets keep Blueprint graph references pointing at them. */
    Recreate,
};

/** DSL -> Widget Blueprint asset. The only place where a WBP is created or rewritten, so the
 *  parent-class rule lives here and nowhere else: the asset parent is UUserWidget (or the project's
 *  configured base), and every widget inside the tree comes from FXmlTagRegistry -- engine classes. */
class FXmlWidgetBaker
{
public:
    static void RegisterMenus();

    /** Pick a DSL file and create a new asset; fails if the target already exists. */
    static bool BakeFromDialog();

    /** Pick a DSL file and rebuild the asset at the conventional path (creating it if missing). */
    static bool RebakeFromDialog();

    static UWidgetBlueprint* BakeFile(const FString& DslFilePath, const FString& AssetPath, EXmlBakeMode Mode, FString& OutError);
    static UWidgetBlueprint* BakeString(const FString& XmlContent, const FString& AssetPath, EXmlBakeMode Mode, FString& OutError);

    /** Turns "/Game/UI/Menu" or an empty string into a package path; the asset name is derived. */
    static FString MakeAssetPath(const FString& InAssetPath, const FString& InFallbackName);
};
