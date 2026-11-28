#pragma once

#include "CoreMinimal.h"

/**
 * DSL -> C++ `UPROPERTY(meta=(BindWidget))` declarations.
 *
 * The other half of "one DSL produces both a WBP and the C++ structure that reads it": once the
 * widget tree is baked from native/host classes, the matching declarations can be generated instead
 * of hand-written, and they can never drift from the DSL.
 *
 * Type resolution follows the same rules as the builder, so a `WidgetClassMap` override produces the
 * host class in the declaration, and a WBP reference degrades to its nearest C++ base (a generated
 * `_C` class has no C++ type of its own).
 */
class FXmlHeaderGenerator
{
public:
    static bool GenerateFromDialog();
    static bool GenerateFile(const FString& DslFilePath, const FString& OutFilePath, FString& OutError);
    static bool GenerateString(const FString& XmlContent, const FString& SourceName, FString& OutHeader, FString& OutError);

    /** Conventional output path for a DSL file: sibling file named `<Dsl>_Bindings.h`. */
    static FString MakeHeaderPath(const FString& DslFilePath);
};
