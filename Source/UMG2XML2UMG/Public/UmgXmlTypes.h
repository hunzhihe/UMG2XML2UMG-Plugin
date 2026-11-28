#pragma once

#include "CoreMinimal.h"

/**
 * One control event the DSL wants wired, e.g. <Button OnClicked="HandleConfirm"/>.
 *
 * The baker turns each of these into a Blueprint event stub (UK2Node_ComponentBoundEvent), which is
 * how UMG itself represents "this button has an OnClicked handler": the node owns the generated
 * function and registers a UComponentDelegateBinding at compile time.
 */
struct FXmlWidgetBinding
{
    FName WidgetName;

    /** Delegate property on the widget class, e.g. "OnClicked". */
    FName EventName;

    /** Requested handler name; None lets the Blueprint compiler name the generated event. */
    FName FunctionName;
};

/**
 * One parsed DSL node.
 *
 * Deliberately a plain C++ struct rather than a USTRUCT: Children is recursively nested (UHT cannot
 * reflect that) and the DSL is an editor-time exchange format, not a runtime/Blueprint API. Keeping
 * it reflection-free also keeps the Runtime module free of UHT surface beyond UUmgXmlSettings.
 */
struct FXmlWidgetDesc
{
    /** DSL tag, e.g. "Text". Empty on a failed parse. */
    FString Tag;

    /** Value of the Name attribute; unique per tree, used as the UMG widget name. */
    FString Name;

    /** Optional Class="..." attribute. Holds a class path for host subclasses and UserWidget
     *  references; when set it wins over the tag table so the round trip keeps the exact class. */
    FString ClassPath;

    /** Raw attributes, minus Name/Class. */
    TMap<FString, FString> Attributes;

    /** Trimmed element text, e.g. the value inside <Text Name="Title">Hello</Text>. */
    FString Content;

    TArray<FXmlWidgetDesc> Children;

    const FString* Find(const TCHAR* Key) const
    {
        return Attributes.Find(Key);
    }

    FString Get(const TCHAR* Key, const FString& DefaultValue = FString()) const
    {
        const FString* Found = Attributes.Find(Key);
        return Found ? *Found : DefaultValue;
    }

    bool Has(const TCHAR* Key) const
    {
        return Attributes.Contains(Key);
    }
};
