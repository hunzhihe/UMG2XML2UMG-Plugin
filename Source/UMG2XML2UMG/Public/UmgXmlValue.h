#pragma once

#include "CoreMinimal.h"
#include "UObject/Class.h"
#include "UmgXmlTypes.h"

/**
 * Scalar attribute grammar, shared by the builder (text -> value) and the exporter (value -> text)
 * so both directions can never drift apart.
 *
 *   Color    #RRGGBB | #AARRGGBB | (R,G,B) | (R,G,B,A)          channels are 0-255
 *   Margin   8 | 8,4 | 8,4,8,4                                  all | H,V | L,T,R,B
 *   Vector2D 12,4
 *   Bool     true | false | 1 | 0
 *   Enum     UENUM name, case-insensitive; "Projected" style short names are accepted
 */
class UMG2XML2UMG_API FXmlValue
{
public:
    static bool Color(const FString& In, FLinearColor& OutColor);
    static FString ColorToString(const FLinearColor& InColor);

    static bool Margin(const FString& In, FMargin& OutMargin);
    static FString MarginToString(const FMargin& InMargin);

    static bool Float(const FString& In, float& OutValue);
    static bool Int(const FString& In, int32& OutValue);
    static bool Bool(const FString& In, bool& OutValue);

    static bool Vector2D(const FString& In, FVector2D& OutValue);
    static FString Vector2DToString(const FVector2D& InValue);

    /** Number formatting that stays stable across a round trip (no trailing zeros, invariant culture). */
    static FString FloatToString(float InValue);

    /** FSlateChildSize grammar: "auto" | "fill" | "fill:2.5". */
    static bool ChildSize(const FString& In, struct FSlateChildSize& OutValue);
};

/** Generic UENUM name -> value lookup.
 *
 *  Accepts the exact short name, a case-insensitive match, and the trailing segment after '_' or
 *  '::' so DSL authors can write "Fill" / "Center" instead of "HAlign_Fill" / "ETextJustify::Center". */
template <typename TEnumType>
bool UmgXmlEnumValue(const FString& In, TEnumType& OutValue)
{
    const UEnum* Enum = StaticEnum<TEnumType>();
    if (!Enum)
    {
        return false;
    }

    const FString Value = In.TrimStartAndEnd();
    if (Value.IsEmpty())
    {
        return false;
    }

    const int32 ExactIndex = Enum->GetIndexByNameString(Value);
    if (ExactIndex != INDEX_NONE)
    {
        OutValue = static_cast<TEnumType>(Enum->GetValueByIndex(ExactIndex));
        return true;
    }

    int32 SeparatorIndex = INDEX_NONE;
    const FString ShortValue = Value.FindLastChar(TEXT(':'), SeparatorIndex)
        ? Value.Mid(SeparatorIndex + 1)
        : Value;

    for (int32 Index = 0; Index < Enum->NumEnums() - 1; ++Index)
    {
        const FString EnumName = Enum->GetNameStringByIndex(Index);

        int32 EnumSeparatorIndex = INDEX_NONE;
        const FString EnumShortName = EnumName.FindLastChar(TEXT('_'), EnumSeparatorIndex)
            ? EnumName.Mid(EnumSeparatorIndex + 1)
            : EnumName;

        if (EnumShortName.Equals(ShortValue, ESearchCase::IgnoreCase) ||
            EnumName.Equals(ShortValue, ESearchCase::IgnoreCase))
        {
            OutValue = static_cast<TEnumType>(Enum->GetValueByIndex(Index));
            return true;
        }
    }

    return false;
}

/** Readable name for a UENUM value: the trailing segment after '_' ("HAlign_Center" -> "Center"). */
template <typename TEnumType>
FString UmgXmlEnumName(TEnumType Value)
{
    const UEnum* Enum = StaticEnum<TEnumType>();
    if (!Enum)
    {
        return FString();
    }

    const FString Name = Enum->GetNameStringByValue(static_cast<int64>(Value));

    int32 SeparatorIndex = INDEX_NONE;
    if (Name.FindLastChar(TEXT('_'), SeparatorIndex))
    {
        return Name.Mid(SeparatorIndex + 1);
    }
    return Name;
}
