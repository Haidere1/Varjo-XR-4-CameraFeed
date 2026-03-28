// Fill out your copyright notice in the Description page of Project Settings.

using System.IO;
using UnrealBuildTool;

public class VarjoOpenXRGame : ModuleRules
{
	public VarjoOpenXRGame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "D3D12RHI", "RHI","HeadMountedDisplay","XRBase",
        "RenderCore", });
        PublicIncludePaths.Add(
    Path.Combine(ModuleDirectory, "..", "ThirdParty", "DirectX-Headers-main", "include", "directx")
);
        PrivateIncludePaths.AddRange(new string[]
        {
            Path.Combine(EngineDirectory, "Source/Runtime/D3D12RHI/Private"),
            Path.Combine(EngineDirectory, "Source/Runtime/D3D12RHI/Private/Windows")
        });

        string VarjoPath = Path.Combine(ModuleDirectory, "../../ThirdParty/varjo-sdk");

        string IncludePath = Path.Combine(VarjoPath, "include");
        string LibPath = Path.Combine(VarjoPath, "lib");
        string BinPath = Path.Combine(VarjoPath, "bin");

        // Include headers
        PublicIncludePaths.Add(IncludePath);

        // Link library
        PublicAdditionalLibraries.Add(Path.Combine(LibPath, "VarjoLib.lib"));

        // Ensure DLL is copied to output
        PublicDelayLoadDLLs.Add("VarjoLib.dll");
        RuntimeDependencies.Add(Path.Combine(BinPath, "VarjoLib.dll"));


        // Uncomment if you are using Slate UI
        // PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

        // Uncomment if you are using online features
        // PrivateDependencyModuleNames.Add("OnlineSubsystem");

        // To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
    }
}
