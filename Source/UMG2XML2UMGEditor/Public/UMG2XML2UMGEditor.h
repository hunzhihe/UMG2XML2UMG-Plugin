#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

/** Registers the UMG2XML2UMG editor menu entries and console commands. */
class FUMG2XML2UMGEditorModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;

private:
    TArray<class IConsoleObject*> ConsoleCommands;
};
