#include "UmgXmlBaker.h"

#include "UMG2XML2UMG.h"
#include "UmgXmlBuilder.h"
#include "UmgXmlDslExporter.h"
#include "UmgXmlDslParser.h"
#include "UmgXmlHeaderGenerator.h"
#include "UmgXmlSettings.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ContentWidget.h"
#include "Components/PanelWidget.h"
#include "Components/Widget.h"
#include "DesktopPlatformModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2_Actions.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_Event.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "ScopedTransaction.h"
#include "ToolMenus.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "WidgetBlueprint.h"

#define LOCTEXT_NAMESPACE "UmgXmlBaker"

namespace
{
    /** Resolves every node's class up front, so a bad tag is reported before an asset is touched. */
    bool CollectExpectedClasses(
        const FXmlWidgetDesc& Node,
        const FXmlBuildContext& Context,
        TMap<FString, UClass*>& OutClasses,
        FString& OutError)
    {
        UClass* WidgetClass = FXmlBuilder::ResolveWidgetClass(Node, Context, OutError);
        if (!WidgetClass)
        {
            return false;
        }

        if (!Node.Name.IsEmpty())
        {
            OutClasses.Add(Node.Name, WidgetClass);
        }

        for (const FXmlWidgetDesc& Child : Node.Children)
        {
            if (!CollectExpectedClasses(Child, Context, OutClasses, OutError))
            {
                return false;
            }
        }
        return true;
    }

    /**
     * Detaches every widget of an existing tree and splits them into "keep" and "discard".
     *
     * Keeping a widget means the rebake reuses the very same object, which is what preserves
     * Blueprint graph references and event bindings across a rebake. A widget is kept only when the
     * DSL still declares the same name mapping to the same class; everything else is renamed into
     * the transient package so its name becomes free again.
     */
    void PrepareExistingWidgets(
        UWidgetBlueprint* Blueprint,
        const TMap<FString, UClass*>& ExpectedClasses,
        TMap<FName, UWidget*>& OutReusable,
        int32& OutDiscarded)
    {
        UWidgetTree* Tree = Blueprint->WidgetTree;
        if (!Tree)
        {
            return;
        }

        TArray<UWidget*> Existing;
        Tree->GetAllWidgets(Existing);
        if (Tree->RootWidget && !Existing.Contains(Tree->RootWidget))
        {
            Existing.Add(Tree->RootWidget);
        }

        // Detach everything before classifying: clearing a panel would otherwise make its children
        // unreachable for the detach pass.
        for (UWidget* Widget : Existing)
        {
            if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
            {
                Panel->ClearChildren();
            }
            else if (UContentWidget* ContentWidget = Cast<UContentWidget>(Widget))
            {
                ContentWidget->SetContent(nullptr);
            }
        }
        Tree->RootWidget = nullptr;

        for (UWidget* Widget : Existing)
        {
            UClass* const* Expected = ExpectedClasses.Find(Widget->GetName());
            if (Expected && *Expected && Widget->GetClass() == *Expected)
            {
                OutReusable.Add(Widget->GetFName(), Widget);
                continue;
            }

            Tree->RemoveWidget(Widget);

            const FName UnusedName = MakeUniqueObjectName(GetTransientPackage(), Widget->GetClass(), Widget->GetFName());
            Widget->Rename(*UnusedName.ToString(), GetTransientPackage(), REN_DontCreateRedirectors);
            Widget->MarkAsGarbage();
            ++OutDiscarded;
        }
    }

    /**
     * Turns declared event bindings into Blueprint event stubs.
     *
     * A widget event in UMG is a UK2Node_ComponentBoundEvent in the event graph: the node owns the
     * generated function and registers a UComponentDelegateBinding at compile time. Creating the
     * node is the whole "code generation" -- there is no separate function to write.
     *
     * Bindings that already exist are left untouched: a rebake must never delete a handler someone
     * has already put logic into.
     */
    bool ApplyEventBindings(
        UWidgetBlueprint* Blueprint,
        const TArray<FXmlWidgetBinding>& Bindings,
        FString& OutError)
    {
        if (Bindings.Num() == 0)
        {
            return true;
        }

        UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
        if (!EventGraph)
        {
            OutError += TEXT("event bindings: the widget blueprint has no event graph\n");
            return false;
        }

        if (!Blueprint->SkeletonGeneratedClass)
        {
            OutError += TEXT("event bindings: the widget blueprint has no skeleton class yet\n");
            return false;
        }

        // A rebake never deletes handler logic, but silence would hide drift between DSL and blueprint.
        for (const UEdGraphNode* GraphNode : EventGraph->Nodes)
        {
            const UK2Node_ComponentBoundEvent* ExistingBinding = Cast<UK2Node_ComponentBoundEvent>(GraphNode);
            if (!ExistingBinding)
            {
                continue;
            }

            const bool bStillDeclared = Bindings.ContainsByPredicate(
                [ExistingBinding](const FXmlWidgetBinding& Binding)
                {
                    return Binding.WidgetName == ExistingBinding->ComponentPropertyName
                        && Binding.EventName == ExistingBinding->DelegatePropertyName;
                });

            if (!bStillDeclared && !ExistingBinding->ComponentPropertyName.IsNone())
            {
                UE_LOG(LogUmgXml, Warning,
                    TEXT("%s.%s has a handler in the blueprint that the DSL no longer declares; it is kept, because a rebake must never delete handler logic"),
                    *ExistingBinding->ComponentPropertyName.ToString(),
                    *ExistingBinding->DelegatePropertyName.ToString());
            }
        }

        float NodeX = 0.f;
        float NodeY = 0.f;
        for (const UEdGraphNode* ExistingNode : EventGraph->Nodes)
        {
            if (ExistingNode)
            {
                NodeY = FMath::Max(NodeY, ExistingNode->NodePosY + 220.f);
            }
        }

        for (const FXmlWidgetBinding& Binding : Bindings)
        {
            const UK2Node_Event* ExistingEvent = FKismetEditorUtilities::FindBoundEventForComponent(
                Blueprint, Binding.EventName, Binding.WidgetName);
            if (ExistingEvent)
            {
                // Already wired by an earlier bake or by hand; keep it and its implementation.
                continue;
            }

            UWidget* Widget = Blueprint->WidgetTree ? Blueprint->WidgetTree->FindWidget(Binding.WidgetName) : nullptr;
            if (!Widget)
            {
                OutError += FString::Printf(TEXT("event bindings: widget \"%s\" is not in the tree\n"),
                    *Binding.WidgetName.ToString());
                return false;
            }

            FObjectProperty* WidgetProperty = FindFProperty<FObjectProperty>(Blueprint->SkeletonGeneratedClass, Binding.WidgetName);
            if (!WidgetProperty)
            {
                OutError += FString::Printf(
                    TEXT("event bindings: \"%s\" is not a Blueprint variable; a bound widget must be exposed as a variable\n"),
                    *Binding.WidgetName.ToString());
                return false;
            }

            FMulticastDelegateProperty* DelegateProperty = FindFProperty<FMulticastDelegateProperty>(Widget->GetClass(), Binding.EventName);
            if (!DelegateProperty)
            {
                OutError += FString::Printf(TEXT("event bindings: %s has no delegate \"%s\"\n"),
                    *Widget->GetClass()->GetName(), *Binding.EventName.ToString());
                return false;
            }

            UClass* DelegateOwnerClass = DelegateProperty->GetOwner<UClass>();
            const FName RequestedFunctionName = Binding.FunctionName;
            const bool bWantsCustomName = !RequestedFunctionName.IsNone()
                && !RequestedFunctionName.ToString().Equals(TEXT("true"), ESearchCase::IgnoreCase)
                && !RequestedFunctionName.ToString().Equals(TEXT("1"), ESearchCase::IgnoreCase);

            // InitializeComponentBoundEventParams() is not exported across modules (the class is
            // MinimalAPI), so the same fields are set here directly; everything used is data or inline.
            UK2Node_ComponentBoundEvent* NewNode = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_ComponentBoundEvent>(
                EventGraph, FVector2D(NodeX, NodeY), EK2NewNodeFlags::None,
                [Blueprint, WidgetProperty, DelegateProperty, DelegateOwnerClass, RequestedFunctionName, bWantsCustomName](UK2Node_ComponentBoundEvent* Instance)
                {
                    Instance->ComponentPropertyName = WidgetProperty->GetFName();
                    Instance->DelegatePropertyName = DelegateProperty->GetFName();
                    Instance->DelegateOwnerClass = DelegateOwnerClass ? DelegateOwnerClass->GetAuthoritativeClass() : nullptr;
                    Instance->EventReference.SetFromField<UFunction>(DelegateProperty->SignatureFunction, false);
                    Instance->bOverrideFunction = false;
                    Instance->bInternalEvent = true;

                    if (bWantsCustomName)
                    {
                        Instance->CustomFunctionName = RequestedFunctionName;
                    }
                    else
                    {
                        // Same shape the engine uses in InitializeComponentBoundEventParams, which
                        // cannot be called here (MinimalAPI). Without it the node has no function name
                        // and the binding never reaches the generated class.
                        Instance->CustomFunctionName = FName(*FString::Printf(TEXT("BndEvt__%s_%s_%s_%s"),
                            *Blueprint->GetName(),
                            *WidgetProperty->GetName(),
                            *Instance->GetName(),
                            *Instance->EventReference.GetMemberName().ToString()));
                    }
                });

            if (!NewNode)
            {
                OutError += FString::Printf(TEXT("event bindings: failed to create the \"%s\" node for widget \"%s\"\n"),
                    *Binding.EventName.ToString(), *Binding.WidgetName.ToString());
                return false;
            }

            UE_LOG(LogUmgXml, Log, TEXT("wired %s.%s -> %s"),
                *Binding.WidgetName.ToString(), *Binding.EventName.ToString(),
                *NewNode->CustomFunctionName.ToString());

            NodeY += 220.f;
        }

        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
        return true;
    }

    bool RunBakeFromDialog(EXmlBakeMode Mode)
    {
        IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
        if (!DesktopPlatform)
        {
            FMessageDialog::Open(EAppMsgType::Ok,
                LOCTEXT("NoDesktopPlatform", "UMG2XML2UMG：无法获取桌面平台模块"));
            return false;
        }

        const UUmgXmlSettings* Settings = GetDefault<UUmgXmlSettings>();
        const FString InitialDirectory = Settings->DslRootPath.IsEmpty() ? FPaths::ProjectDir() : Settings->DslRootPath;

        TArray<FString> SelectedFiles;
        const bool bPicked = DesktopPlatform->OpenFileDialog(
            nullptr,
            TEXT("选择 XML DSL 文件"),
            InitialDirectory,
            TEXT(""),
            TEXT("UMG2XML2UMG DSL|*.xml|所有文件|*.*"),
            EFileDialogFlags::None,
            SelectedFiles);

        if (!bPicked || SelectedFiles.Num() == 0)
        {
            return false;
        }

        const FString DslFile = SelectedFiles[0];
        const FString AssetName = FString::Printf(TEXT("WBP_%s"),
            *FXmlDslParser::SanitizeAssetName(FPaths::GetBaseFilename(DslFile)));
        const FString AssetPath = FXmlWidgetBaker::MakeAssetPath(FString(), AssetName);

        FString OutError;
        UWidgetBlueprint* Blueprint = FXmlWidgetBaker::BakeFile(DslFile, AssetPath, Mode, OutError);

        if (Blueprint)
        {
            const bool bRebaked = Mode == EXmlBakeMode::Recreate;
            UE_LOG(LogUmgXml, Log, TEXT("%s succeeded: %s -> %s"),
                bRebaked ? TEXT("rebake") : TEXT("bake"), *DslFile, *AssetPath);

            FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
                bRebaked ? LOCTEXT("RebakeSucceeded", "UMG2XML2UMG：重烘焙完成\n{0}\n-> {1}")
                         : LOCTEXT("BakeSucceeded", "UMG2XML2UMG：烘焙成功\n{0}\n-> {1}"),
                FText::FromString(DslFile), FText::FromString(AssetPath)));
            return true;
        }

        UE_LOG(LogUmgXml, Error, TEXT("bake failed: %s"), *OutError);
        FMessageDialog::Open(EAppMsgType::Ok, FText::Format(
            LOCTEXT("BakeFailed", "UMG2XML2UMG：烘焙失败\n{0}"), FText::FromString(OutError)));
        return false;
    }
}

void FXmlWidgetBaker::RegisterMenus()
{
    UToolMenus* ToolMenus = UToolMenus::Get();
    if (!ToolMenus)
    {
        return;
    }

    UToolMenu* Menu = ToolMenus->ExtendMenu(TEXT("LevelEditor.MainMenu"));
    if (!Menu)
    {
        return;
    }

    FToolMenuSection& Section = Menu->AddSection(TEXT("UMG2XML2UMG"), LOCTEXT("UmgXmlSection", "UMG2XML2UMG"));
    Section.AddSubMenu(
        TEXT("UMG2XML2UMG_SubMenu"),
        LOCTEXT("UmgXmlMenu", "UMG2XML2UMG"),
        LOCTEXT("UmgXmlMenuTooltip", "XML DSL 与原生 UMG 互转工具"),
        FNewToolMenuDelegate::CreateLambda([](UToolMenu* SubMenu)
        {
            FToolMenuSection& SubSection = SubMenu->AddSection(TEXT("UMG2XML2UMG"), LOCTEXT("UmgXmlSection", "UMG2XML2UMG"));

            SubSection.AddMenuEntry(
                TEXT("BakeDslToWidgetBlueprint"),
                LOCTEXT("BakeDsl", "烘焙 DSL 为控件蓝图"),
                LOCTEXT("BakeDslTooltip", "选择 XML DSL 文件生成新的控件蓝图；目标已存在时直接失败"),
                FSlateIcon(),
                FToolUIActionChoice(FExecuteAction::CreateLambda([]() { FXmlWidgetBaker::BakeFromDialog(); })));

            SubSection.AddMenuEntry(
                TEXT("RebakeDslToWidgetBlueprint"),
                LOCTEXT("RebakeDsl", "增量重烘焙到已有控件蓝图"),
                LOCTEXT("RebakeDslTooltip", "按约定路径在原资产上重建，复用同名同类的控件以保留蓝图引用"),
                FSlateIcon(),
                FToolUIActionChoice(FExecuteAction::CreateLambda([]() { FXmlWidgetBaker::RebakeFromDialog(); })));

            SubSection.AddMenuEntry(
                TEXT("GenerateBindingsHeader"),
                LOCTEXT("GenerateHeader", "从 DSL 生成 C++ 绑定头文件"),
                LOCTEXT("GenerateHeaderTooltip", "生成与 DSL 对应的 UPROPERTY(meta=(BindWidget)) 声明，写入 <Dsl>_Bindings.h"),
                FSlateIcon(),
                FToolUIActionChoice(FExecuteAction::CreateLambda([]() { FXmlHeaderGenerator::GenerateFromDialog(); })));

            SubSection.AddMenuEntry(
                TEXT("ExportWidgetBlueprintToDsl"),
                LOCTEXT("ExportWbp", "导出控件蓝图为 DSL"),
                LOCTEXT("ExportWbpTooltip", "选择控件蓝图资产，把控件树导出为 XML DSL 文件"),
                FSlateIcon(),
                FToolUIActionChoice(FExecuteAction::CreateLambda([]() { FXmlDslExporter::ExportFromDialog(); })));
        }));
}

FString FXmlWidgetBaker::MakeAssetPath(const FString& InAssetPath, const FString& InFallbackName)
{
    FString Path = InAssetPath.TrimStartAndEnd();

    if (Path.IsEmpty())
    {
        Path = FString::Printf(TEXT("%s/%s"),
            *GetDefault<UUmgXmlSettings>()->BakedBlueprintOutputPath,
            InFallbackName.IsEmpty() ? TEXT("WBP_Untitled") : *InFallbackName);
    }

    FPaths::NormalizeFilename(Path);

    if (Path.EndsWith(TEXT(".uasset"), ESearchCase::IgnoreCase))
    {
        Path.LeftChopInline(7);
    }

    if (!Path.StartsWith(TEXT("/")))
    {
        Path = TEXT("/") + Path;
    }

    return Path;
}

UWidgetBlueprint* FXmlWidgetBaker::BakeFile(const FString& DslFilePath, const FString& AssetPath, EXmlBakeMode Mode, FString& OutError)
{
    FString XmlContent;
    if (!FFileHelper::LoadFileToString(XmlContent, *DslFilePath))
    {
        OutError = FString::Printf(TEXT("failed to read the DSL file: %s"), *DslFilePath);
        return nullptr;
    }

    UWidgetBlueprint* Blueprint = BakeString(XmlContent, AssetPath, Mode, OutError);

    if (Blueprint && GetDefault<UUmgXmlSettings>()->bGenerateBindingsHeaderOnBake)
    {
        FString HeaderError;
        if (!FXmlHeaderGenerator::GenerateFile(DslFilePath, FXmlHeaderGenerator::MakeHeaderPath(DslFilePath), HeaderError))
        {
            // A failed header must not fail the bake: the asset is already saved and correct.
            UE_LOG(LogUmgXml, Warning, TEXT("bindings header not generated: %s"), *HeaderError);
        }
    }

    return Blueprint;
}

UWidgetBlueprint* FXmlWidgetBaker::BakeString(const FString& XmlContent, const FString& InAssetPath, EXmlBakeMode Mode, FString& OutError)
{
    FXmlWidgetDesc ParsedRoot;
    if (!FXmlDslParser::ParseString(XmlContent, ParsedRoot, OutError))
    {
        return nullptr;
    }
    if (!FXmlDslParser::ValidateNames(ParsedRoot, OutError))
    {
        return nullptr;
    }

    const UUmgXmlSettings* Settings = GetDefault<UUmgXmlSettings>();

    UClass* ParentClass = Settings->BaseWidgetClass.LoadSynchronous();
    if (!ParentClass)
    {
        ParentClass = UUserWidget::StaticClass();
    }

    // ParentClass is a root-only DSL attribute: it selects the WBP's own parent, never a widget class.
    if (const FString* ParentPath = ParsedRoot.Find(TEXT("ParentClass")))
    {
        if (!ParentPath->IsEmpty())
        {
            UClass* CustomParent = LoadClass<UUserWidget>(nullptr, **ParentPath);
            if (!CustomParent)
            {
                OutError = FString::Printf(
                    TEXT("ParentClass \"%s\" could not be loaded; use /Script/Module.Class or a WBP _C class"),
                    **ParentPath);
                return nullptr;
            }
            ParentClass = CustomParent;
        }
    }

    if (!ParentClass->IsChildOf(UUserWidget::StaticClass()))
    {
        OutError = FString::Printf(TEXT("ParentClass \"%s\" is not a UUserWidget subclass"), *ParentClass->GetPathName());
        return nullptr;
    }

    FXmlWidgetDesc RootDesc = ParsedRoot;
    RootDesc.Attributes.Remove(TEXT("ParentClass"));

    const FString AssetPath = MakeAssetPath(InAssetPath, TEXT("WBP_Untitled"));
    const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *AssetPath, *FPaths::GetBaseFilename(AssetPath));

    UObject* ExistingAsset = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
    UWidgetBlueprint* ExistingBlueprint = Cast<UWidgetBlueprint>(ExistingAsset);

    if (ExistingAsset && !ExistingBlueprint)
    {
        OutError = FString::Printf(TEXT("%s exists but is not a Widget Blueprint"), *AssetPath);
        return nullptr;
    }

    if (ExistingBlueprint && Mode == EXmlBakeMode::CreateOnly)
    {
        OutError = FString::Printf(
            TEXT("asset already exists: %s; delete it first, or use the rebake path to update it in place"), *AssetPath);
        return nullptr;
    }

    FXmlBuildContext Context;
    Context.WidgetClassMap = &Settings->WidgetClassMap;
    Context.FontFamilyMap = &Settings->FontFamilyMap;

    // Resolve every class before touching anything, so an unknown tag cannot leave a half-built asset.
    TMap<FString, UClass*> ExpectedClasses;
    if (!CollectExpectedClasses(RootDesc, Context, ExpectedClasses, OutError))
    {
        return nullptr;
    }

    // Then build the whole tree once into a throwaway widget tree. This catches structural mistakes
    // (leaf with children, content widget with two children) while the real asset is still untouched.
    {
        UWidgetTree* ScratchTree = NewObject<UWidgetTree>(GetTransientPackage(), NAME_None, RF_Transient);
        FString ScratchError;
        UWidget* ScratchRoot = FXmlBuilder::BuildNode(ScratchTree, RootDesc, Context, ScratchError);
        ScratchTree->MarkAsGarbage();

        if (!ScratchRoot)
        {
            OutError = FString::Printf(TEXT("the DSL could not be built (the asset was not modified):\n%s"), *ScratchError);
            return nullptr;
        }
    }

    const bool bRecreating = ExistingBlueprint != nullptr;

    // An in-place rebuild is destructive until compilation succeeds, so keep it undoable.
    TUniquePtr<FScopedTransaction> Transaction;
    if (bRecreating && GEditor)
    {
        Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("RebakeWidgetBlueprint", "Rebake Widget Blueprint"));
    }

    UWidgetBlueprint* Blueprint = ExistingBlueprint;
    if (Blueprint)
    {
        Blueprint->Modify();
        Blueprint->WidgetTree->Modify();
    }
    else
    {
        UPackage* Package = CreatePackage(*AssetPath);
        if (!Package)
        {
            OutError = FString::Printf(TEXT("failed to create package: %s"), *AssetPath);
            return nullptr;
        }

        const FString AssetName = FPaths::GetBaseFilename(AssetPath);
        Blueprint = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
            ParentClass, Package, FName(*AssetName), BPTYPE_Normal,
            UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));

        if (!Blueprint || !Blueprint->WidgetTree)
        {
            OutError = FString::Printf(TEXT("failed to create the widget blueprint: %s"), *AssetPath);
            return nullptr;
        }
    }

    TMap<FName, UWidget*> Reusable;
    int32 DiscardedCount = 0;
    if (bRecreating)
    {
        PrepareExistingWidgets(Blueprint, ExpectedClasses, Reusable, DiscardedCount);
        Context.ReusableWidgets = &Reusable;
    }

    int32 ReusedCount = 0;
    int32 CreatedCount = 0;
    Context.ReusedCount = &ReusedCount;
    Context.CreatedCount = &CreatedCount;

    TArray<FXmlWidgetBinding> Bindings;
    Context.OutBindings = &Bindings;

    UWidget* RootWidget = FXmlBuilder::BuildNode(Blueprint->WidgetTree, RootDesc, Context, OutError);
    if (!RootWidget)
    {
        if (bRecreating)
        {
            OutError += TEXT("the asset was left modified but NOT saved; undo (Ctrl+Z) to discard the partial rebuild\n");
        }
        else
        {
            Blueprint->MarkAsGarbage();
        }
        return nullptr;
    }
    Blueprint->WidgetTree->RootWidget = RootWidget;

    // CreateBlueprint compiled once while the tree was empty, so that pass only warned about every
    // missing BindWidget. This second pass is authoritative: a genuinely missing slot is an error.
    Blueprint->bIsNewlyCreated = false;
    FKismetEditorUtilities::CompileBlueprint(Blueprint);

    // Event stubs are created after this pass: they need the skeleton class, which is where widgets
    // become properties the binder can resolve. Creating them requires one more compile.
    if (Blueprint->Status != BS_Error && Bindings.Num() > 0)
    {
        if (ApplyEventBindings(Blueprint, Bindings, OutError))
        {
            FKismetEditorUtilities::CompileBlueprint(Blueprint);
        }
        else
        {
            Blueprint->Status = BS_Error;
        }
    }

    if (Blueprint->Status == BS_Error)
    {
        if (bRecreating)
        {
            OutError += FString::Printf(
                TEXT("blueprint compilation failed for %s (missing or incompatible BindWidget slots, or a bad event binding); the asset was NOT saved, undo (Ctrl+Z) to restore it\n"),
                *FPaths::GetBaseFilename(AssetPath));
        }
        else
        {
            Blueprint->MarkAsGarbage();
            OutError += FString::Printf(
                TEXT("blueprint compilation failed for %s (missing or incompatible BindWidget slots, or a bad event binding); asset was not saved\n"),
                *FPaths::GetBaseFilename(AssetPath));
        }
        return nullptr;
    }

    Blueprint->MarkPackageDirty();

    const TArray<UPackage*> Packages{ Blueprint->GetPackage() };
    if (!UEditorLoadingAndSavingUtils::SavePackages(Packages, false))
    {
        OutError += FString::Printf(TEXT("failed to save the asset: %s\n"), *AssetPath);
        return nullptr;
    }

    // The save already made the change permanent, so there is nothing useful to undo back to.
    if (Transaction)
    {
        Transaction->Cancel();
    }

    UE_LOG(LogUmgXml, Log, TEXT("%s %s: reused %d, created %d, discarded %d"),
        bRecreating ? TEXT("Rebaked") : TEXT("Baked"), *AssetPath, ReusedCount, CreatedCount, DiscardedCount);

    return Blueprint;
}

bool FXmlWidgetBaker::BakeFromDialog()
{
    return RunBakeFromDialog(EXmlBakeMode::CreateOnly);
}

bool FXmlWidgetBaker::RebakeFromDialog()
{
    return RunBakeFromDialog(EXmlBakeMode::Recreate);
}

#undef LOCTEXT_NAMESPACE
