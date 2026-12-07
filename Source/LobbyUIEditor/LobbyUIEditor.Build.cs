using UnrealBuildTool;

public class LobbyUIEditor : ModuleRules
{
    public LobbyUIEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "UMG", "UMGEditor",
            "Slate", "SlateCore", "Kismet", "KismetCompiler", "BlueprintGraph", "AssetRegistry",
            "DedicatedServers", "FPSTemplate", "RenderCore", "RHI", "ImageWrapper", "EnhancedInput", "InputCore", "HTTP", "Json", "AudioModulation", "PhysicsCore"
        });
    }
}
