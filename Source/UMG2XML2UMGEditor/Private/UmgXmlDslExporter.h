#pragma once

#include "CoreMinimal.h"

class UWidgetBlueprint;

/**
 * Widget Blueprint -> DSL.
 *
 * Every widget is written as its tag plus the attributes that differ from the class defaults, so
 * baking the result reproduces the same tree with the same classes. A widget whose class is not an
 * exact table match (host subclass, nested WBP) is written with an explicit Class="..." attribute,
 * which is what makes the reverse direction class-preserving instead of silently degrading it.
 */
class FXmlDslExporter
{
public:
    static bool ExportFromDialog();

    static bool ExportAssetToFile(const FString& AssetPath, const FString& OutFilePath, FString& OutError);
    static bool ExportBlueprintToFile(UWidgetBlueprint* Blueprint, const FString& OutFilePath, FString& OutError);
    static bool ExportBlueprintToString(UWidgetBlueprint* Blueprint, FString& OutXml, FString& OutError);
};
