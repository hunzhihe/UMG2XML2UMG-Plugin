#pragma once

#include "CoreMinimal.h"
#include "UmgXmlTypes.h"

/** XML text -> FXmlWidgetDesc tree. No class resolution happens here: the parser is purely syntactic. */
class UMG2XML2UMG_API FXmlDslParser
{
public:
    static bool ParseString(const FString& XmlContent, FXmlWidgetDesc& OutRoot, FString& OutError);
    static bool ParseFile(const FString& FilePath, FXmlWidgetDesc& OutRoot, FString& OutError);

    /** Widget names must be non-empty, contain only [A-Za-z0-9_], and be unique across the whole
     *  tree: UMG rejects unnamed widgets and silently renames duplicates, which would break
     *  BindWidget matching in the baked WBP. */
    static bool ValidateNames(const FXmlWidgetDesc& Root, FString& OutError);

    /** Turns a file name into a valid asset name ("main-menu" -> "main_menu"). */
    static FString SanitizeAssetName(const FString& InName);
};
