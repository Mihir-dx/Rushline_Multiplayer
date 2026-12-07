using UnrealBuildTool;

public class DedicatedServers : ModuleRules
{
	public DedicatedServers(ReadOnlyTargetRules Target) : base(Target)
	{
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        if (Target.Platform == UnrealTargetPlatform.Win64 && Target.Type != TargetType.Server)
            PrivateDependencyModuleNames.AddRange(new string[] { "EOSShared", "EOSSDK", "SocketSubsystemEOS", "Sockets", "ApplicationCore" });
        if (Target.Platform == UnrealTargetPlatform.Win64 && Target.Type != TargetType.Server)
            PublicSystemLibraries.AddRange(new string[] { "dxgi.lib", "gdi32.lib" });
        bool WithUpscaling = Target.Type != TargetType.Server && Target.Platform == UnrealTargetPlatform.Win64;
        PublicDefinitions.Add("RUSHLINE_WITH_UPSCALING=" + (WithUpscaling ? "1" : "0"));
        if (WithUpscaling)
            PrivateDependencyModuleNames.AddRange(new string[] { "DLSSBlueprint", "FFXFSR3TemporalUpscaling", "RHI", "RenderCore", "Renderer" });

        PublicDependencyModuleNames.AddRange(new string[] {
            "Core",
            "CoreUObject",
            "DeveloperSettings",
            "Engine",
            "GameplayTags",
            "HTTP",
            "NetCore",
            "UMG",
            "InputCore"
        });
        
        // ONLY include GameLift if building for the Dedicated Server target
        if (Target.Type == TargetType.Server)
        {
	        PublicDependencyModuleNames.Add("GameLiftServerSDK");
        }

        PrivateDependencyModuleNames.AddRange(new string[] {
            "Slate",
            "SlateCore",
            "ApplicationCore",
            "Json",
            "JsonUtilities",
            "AudioModulation"
        });    
	}
}
