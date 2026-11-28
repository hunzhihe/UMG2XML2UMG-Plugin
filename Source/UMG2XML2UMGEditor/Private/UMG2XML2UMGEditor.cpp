#include "UMG2XML2UMGEditor.h"

#include "UMG2XML2UMG.h"
#include "UmgXmlBaker.h"
#include "UmgXmlDslExporter.h"
#include "UmgXmlHeaderGenerator.h"

#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

IMPLEMENT_MODULE(FUMG2XML2UMGEditorModule, UMG2XML2UMGEditor)

namespace
{
    void RunBakeCommand(const TArray<FString>& Args, EXmlBakeMode Mode)
    {
        const TCHAR* CommandName = Mode == EXmlBakeMode::Recreate ? TEXT("UMG2XML2UMG.Rebake") : TEXT("UMG2XML2UMG.Bake");

        if (Args.Num() < 1)
        {
            UE_LOG(LogUmgXml, Warning, TEXT("usage: %s <DslFile> [AssetPath]"), CommandName);
            return;
        }

        const FString AssetPath = Args.Num() > 1 ? Args[1] : FString();

        FString OutError;
        if (FXmlWidgetBaker::BakeFile(Args[0], AssetPath, Mode, OutError))
        {
            UE_LOG(LogUmgXml, Log, TEXT("%s succeeded: %s"), CommandName, *Args[0]);
        }
        else
        {
            UE_LOG(LogUmgXml, Error, TEXT("%s failed: %s"), CommandName, *OutError);
        }
    }

    /** UMG2XML2UMG.Bake <DslFile> [AssetPath] - create only, fails when the asset exists. */
    void BakeCommand(const TArray<FString>& Args)
    {
        RunBakeCommand(Args, EXmlBakeMode::CreateOnly);
    }

    /** UMG2XML2UMG.Rebake <DslFile> [AssetPath] - rebuild in place, reusing matching widgets. */
    void RebakeCommand(const TArray<FString>& Args)
    {
        RunBakeCommand(Args, EXmlBakeMode::Recreate);
    }

    /** UMG2XML2UMG.GenerateHeader <DslFile> [OutFile] */
    void GenerateHeaderCommand(const TArray<FString>& Args)
    {
        if (Args.Num() < 1)
        {
            UE_LOG(LogUmgXml, Warning, TEXT("usage: UMG2XML2UMG.GenerateHeader <DslFile> [OutFile]"));
            return;
        }

        const FString OutFile = Args.Num() > 1 ? Args[1] : FXmlHeaderGenerator::MakeHeaderPath(Args[0]);

        FString OutError;
        if (FXmlHeaderGenerator::GenerateFile(Args[0], OutFile, OutError))
        {
            UE_LOG(LogUmgXml, Log, TEXT("header generated: %s"), *OutFile);
        }
        else
        {
            UE_LOG(LogUmgXml, Error, TEXT("header generation failed: %s"), *OutError);
        }
    }

    /** UMG2XML2UMG.Export <AssetPath> <OutFile> */
    void ExportCommand(const TArray<FString>& Args)
    {
        if (Args.Num() < 2)
        {
            UE_LOG(LogUmgXml, Warning, TEXT("usage: UMG2XML2UMG.Export <AssetPath> <OutFile>"));
            return;
        }

        FString OutError;
        if (FXmlDslExporter::ExportAssetToFile(Args[0], Args[1], OutError))
        {
            UE_LOG(LogUmgXml, Log, TEXT("export succeeded: %s -> %s"), *Args[0], *Args[1]);
        }
        else
        {
            UE_LOG(LogUmgXml, Error, TEXT("export failed: %s"), *OutError);
        }
    }
}

void FUMG2XML2UMGEditorModule::StartupModule()
{
    FXmlWidgetBaker::RegisterMenus();

    IConsoleManager& ConsoleManager = IConsoleManager::Get();
    ConsoleCommands.Add(ConsoleManager.RegisterConsoleCommand(
        TEXT("UMG2XML2UMG.Bake"),
        TEXT("UMG2XML2UMG.Bake <DslFile> [AssetPath] - build a new WBP from an XML DSL file"),
        FConsoleCommandWithArgsDelegate::CreateStatic(&BakeCommand)));

    ConsoleCommands.Add(ConsoleManager.RegisterConsoleCommand(
        TEXT("UMG2XML2UMG.Rebake"),
        TEXT("UMG2XML2UMG.Rebake <DslFile> [AssetPath] - rebuild an existing WBP in place from an XML DSL file"),
        FConsoleCommandWithArgsDelegate::CreateStatic(&RebakeCommand)));

    ConsoleCommands.Add(ConsoleManager.RegisterConsoleCommand(
        TEXT("UMG2XML2UMG.GenerateHeader"),
        TEXT("UMG2XML2UMG.GenerateHeader <DslFile> [OutFile] - write the matching BindWidget declarations"),
        FConsoleCommandWithArgsDelegate::CreateStatic(&GenerateHeaderCommand)));

    ConsoleCommands.Add(ConsoleManager.RegisterConsoleCommand(
        TEXT("UMG2XML2UMG.Export"),
        TEXT("UMG2XML2UMG.Export <AssetPath> <OutFile> - write a WBP's widget tree to an XML DSL file"),
        FConsoleCommandWithArgsDelegate::CreateStatic(&ExportCommand)));
}

void FUMG2XML2UMGEditorModule::ShutdownModule()
{
    IConsoleManager& ConsoleManager = IConsoleManager::Get();
    for (IConsoleObject* Command : ConsoleCommands)
    {
        if (Command)
        {
            ConsoleManager.UnregisterConsoleObject(Command);
        }
    }
    ConsoleCommands.Empty();
}
