#include "UmgXmlValue.h"

#include "Components/SlateWrapperTypes.h"

bool FXmlValue::Color(const FString& In, FLinearColor& OutColor)
{
    FString Text = In.TrimStartAndEnd();

    if (Text.StartsWith(TEXT("#")))
    {
        // #RRGGBB or #AARRGGBB: FColor::FromHex expects RRGGBBAA, so the alpha pair is rotated to the back.
        if (Text.Len() == 7)
        {
            OutColor = FLinearColor(FColor::FromHex(Text));
            return true;
        }
        if (Text.Len() == 9)
        {
            const FString Hex = Text.Mid(1);
            OutColor = FLinearColor(FColor::FromHex(Hex.Mid(2) + Hex.Mid(0, 2)));
            return true;
        }
        return false;
    }

    if (Text.StartsWith(TEXT("(")) && Text.EndsWith(TEXT(")")))
    {
        Text = Text.Mid(1, Text.Len() - 2);
    }

    TArray<FString> Parts;
    Text.ParseIntoArray(Parts, TEXT(","), true);
    if (Parts.Num() < 3 || Parts.Num() > 4)
    {
        return false;
    }

    float Channels[4] = { 0.f, 0.f, 0.f, 255.f };
    for (int32 Index = 0; Index < Parts.Num(); ++Index)
    {
        if (!Float(Parts[Index], Channels[Index]))
        {
            return false;
        }
    }

    const FColor Color(
        static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Channels[0], 0.f, 255.f))),
        static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Channels[1], 0.f, 255.f))),
        static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Channels[2], 0.f, 255.f))),
        static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Channels[3], 0.f, 255.f))));

    OutColor = FLinearColor(Color);
    return true;
}

FString FXmlValue::ColorToString(const FLinearColor& InColor)
{
    const FColor Color = InColor.ToFColor(true);
    return FString::Printf(TEXT("#%02X%02X%02X%02X"), Color.A, Color.R, Color.G, Color.B);
}

bool FXmlValue::Margin(const FString& In, FMargin& OutMargin)
{
    FString Text = In.TrimStartAndEnd();
    if (Text.StartsWith(TEXT("(")) && Text.EndsWith(TEXT(")")))
    {
        Text = Text.Mid(1, Text.Len() - 2);
    }

    TArray<FString> Parts;
    Text.ParseIntoArray(Parts, TEXT(","), true);

    TArray<float> Values;
    Values.Reserve(Parts.Num());
    for (const FString& Part : Parts)
    {
        float Value = 0.f;
        if (!Float(Part, Value))
        {
            return false;
        }
        Values.Add(Value);
    }

    switch (Values.Num())
    {
    case 1:
        OutMargin = FMargin(Values[0]);
        return true;
    case 2:
        OutMargin = FMargin(Values[0], Values[1]);
        return true;
    case 4:
        OutMargin = FMargin(Values[0], Values[1], Values[2], Values[3]);
        return true;
    default:
        return false;
    }
}

FString FXmlValue::MarginToString(const FMargin& InMargin)
{
    // Collapse to the shortest form that reproduces the same margin.
    if (InMargin.Left == InMargin.Top && InMargin.Left == InMargin.Right && InMargin.Left == InMargin.Bottom)
    {
        return FloatToString(InMargin.Left);
    }
    if (InMargin.Left == InMargin.Right && InMargin.Top == InMargin.Bottom)
    {
        return FString::Printf(TEXT("%s,%s"), *FloatToString(InMargin.Left), *FloatToString(InMargin.Top));
    }
    return FString::Printf(TEXT("%s,%s,%s,%s"),
        *FloatToString(InMargin.Left), *FloatToString(InMargin.Top),
        *FloatToString(InMargin.Right), *FloatToString(InMargin.Bottom));
}

bool FXmlValue::Float(const FString& In, float& OutValue)
{
    return LexTryParseString(OutValue, *In.TrimStartAndEnd());
}

bool FXmlValue::Int(const FString& In, int32& OutValue)
{
    return LexTryParseString(OutValue, *In.TrimStartAndEnd());
}

bool FXmlValue::Bool(const FString& In, bool& OutValue)
{
    const FString Value = In.TrimStartAndEnd().ToLower();
    if (Value == TEXT("true") || Value == TEXT("1"))
    {
        OutValue = true;
        return true;
    }
    if (Value == TEXT("false") || Value == TEXT("0"))
    {
        OutValue = false;
        return true;
    }
    return false;
}

bool FXmlValue::Vector2D(const FString& In, FVector2D& OutValue)
{
    TArray<FString> Parts;
    In.TrimStartAndEnd().ParseIntoArray(Parts, TEXT(","), true);
    if (Parts.Num() != 2)
    {
        return false;
    }

    float X = 0.f;
    float Y = 0.f;
    if (!Float(Parts[0], X) || !Float(Parts[1], Y))
    {
        return false;
    }

    OutValue = FVector2D(X, Y);
    return true;
}

FString FXmlValue::Vector2DToString(const FVector2D& InValue)
{
    return FString::Printf(TEXT("%s,%s"), *FloatToString(InValue.X), *FloatToString(InValue.Y));
}

FString FXmlValue::FloatToString(float InValue)
{
    // %g keeps 12.000000 out of the DSL while staying locale-independent.
    FString Result = FString::Printf(TEXT("%.6g"), InValue);
    if (Result == TEXT("-0"))
    {
        Result = TEXT("0");
    }
    return Result;
}

bool FXmlValue::ChildSize(const FString& In, FSlateChildSize& OutValue)
{
    FString Text = In.TrimStartAndEnd();
    if (Text.IsEmpty())
    {
        return false;
    }

    float Weight = 1.f;
    int32 ColonIndex = INDEX_NONE;
    if (Text.FindChar(TEXT(':'), ColonIndex))
    {
        if (!Float(Text.Mid(ColonIndex + 1), Weight))
        {
            return false;
        }
        Text = Text.Left(ColonIndex);
    }

    Text.TrimStartAndEndInline();

    if (Text.Equals(TEXT("auto"), ESearchCase::IgnoreCase))
    {
        OutValue = FSlateChildSize(ESlateSizeRule::Automatic);
        return true;
    }
    if (Text.Equals(TEXT("fill"), ESearchCase::IgnoreCase))
    {
        OutValue = FSlateChildSize(ESlateSizeRule::Fill);
        OutValue.Value = Weight;
        return true;
    }
    return false;
}
