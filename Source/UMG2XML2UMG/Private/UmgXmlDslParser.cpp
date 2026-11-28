#include "UmgXmlDslParser.h"

#include "XmlFile.h"
#include "XmlNode.h"
#include "Misc/FileHelper.h"

namespace
{
    void ConvertNode(const FXmlNode* InNode, FXmlWidgetDesc& OutDesc)
    {
        OutDesc.Tag = InNode->GetTag();

        for (const FXmlAttribute& Attribute : InNode->GetAttributes())
        {
            const FString AttributeName = Attribute.GetTag();
            if (AttributeName == TEXT("Name"))
            {
                OutDesc.Name = Attribute.GetValue();
            }
            else if (AttributeName == TEXT("Class"))
            {
                OutDesc.ClassPath = Attribute.GetValue();
            }
            else
            {
                OutDesc.Attributes.Add(AttributeName, Attribute.GetValue());
            }
        }

        // A node with element children reports empty content, so this only picks up real inner text.
        const FString Content = InNode->GetContent();
        if (!Content.TrimStartAndEnd().IsEmpty())
        {
            OutDesc.Content = Content.TrimStartAndEnd();
        }

        for (const FXmlNode* ChildNode : InNode->GetChildrenNodes())
        {
            if (!ChildNode)
            {
                continue;
            }
            FXmlWidgetDesc ChildDesc;
            ConvertNode(ChildNode, ChildDesc);
            OutDesc.Children.Add(MoveTemp(ChildDesc));
        }
    }

    bool ValidateNamesRecursive(const FXmlWidgetDesc& Node, TSet<FString>& SeenNames, FString& OutError)
    {
        if (Node.Name.IsEmpty())
        {
            OutError = FString::Printf(
                TEXT("node <%s> has no Name attribute; every widget needs a unique name so the baked WBP can bind it"),
                *Node.Tag);
            return false;
        }

        for (const TCHAR Character : Node.Name)
        {
            const bool bIsAllowed =
                (Character >= TEXT('A') && Character <= TEXT('Z')) ||
                (Character >= TEXT('a') && Character <= TEXT('z')) ||
                (Character >= TEXT('0') && Character <= TEXT('9')) ||
                Character == TEXT('_');
            if (!bIsAllowed)
            {
                OutError = FString::Printf(
                    TEXT("node Name \"%s\" contains an illegal character '%c'; only letters, digits, and underscores are allowed"),
                    *Node.Name, Character);
                return false;
            }
        }

        if (SeenNames.Contains(Node.Name))
        {
            OutError = FString::Printf(TEXT("node Name \"%s\" is duplicated; widget names must be unique in the tree"), *Node.Name);
            return false;
        }
        SeenNames.Add(Node.Name);

        for (const FXmlWidgetDesc& Child : Node.Children)
        {
            if (!ValidateNamesRecursive(Child, SeenNames, OutError))
            {
                return false;
            }
        }

        return true;
    }
}

bool FXmlDslParser::ParseString(const FString& XmlContent, FXmlWidgetDesc& OutRoot, FString& OutError)
{
    FXmlFile XmlFile;
    if (!XmlFile.LoadFile(XmlContent, EConstructMethod::ConstructFromBuffer))
    {
        OutError = XmlFile.GetLastError();
        if (OutError.IsEmpty())
        {
            OutError = TEXT("failed to parse the XML document");
        }
        return false;
    }

    const FXmlNode* RootNode = XmlFile.GetRootNode();
    if (!RootNode)
    {
        OutError = TEXT("the XML document has no root element");
        return false;
    }

    OutRoot = FXmlWidgetDesc();
    ConvertNode(RootNode, OutRoot);
    return true;
}

bool FXmlDslParser::ParseFile(const FString& FilePath, FXmlWidgetDesc& OutRoot, FString& OutError)
{
    FString XmlContent;
    if (!FFileHelper::LoadFileToString(XmlContent, *FilePath))
    {
        OutError = FString::Printf(TEXT("failed to read the DSL file: %s"), *FilePath);
        return false;
    }

    if (!ParseString(XmlContent, OutRoot, OutError))
    {
        OutError = FString::Printf(TEXT("%s: %s"), *FilePath, *OutError);
        return false;
    }

    return true;
}

bool FXmlDslParser::ValidateNames(const FXmlWidgetDesc& Root, FString& OutError)
{
    TSet<FString> SeenNames;
    return ValidateNamesRecursive(Root, SeenNames, OutError);
}

FString FXmlDslParser::SanitizeAssetName(const FString& InName)
{
    FString Result = InName;
    for (TCHAR& Character : Result)
    {
        if (Character == TEXT(' ') || Character == TEXT('-') || Character == TEXT('.') || Character == TEXT('+'))
        {
            Character = TEXT('_');
        }
    }
    return Result;
}
