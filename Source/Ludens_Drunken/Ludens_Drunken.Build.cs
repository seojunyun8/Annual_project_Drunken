// Fill out your copyright notice in the Description page of Project Settings.

using UnrealBuildTool;

public class Ludens_Drunken : ModuleRules
{
	public Ludens_Drunken(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "UMG", "Slate", "SlateCore" });

		PrivateDependencyModuleNames.Add("Niagara");
		PrivateDependencyModuleNames.Add("MoviePlayer");

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "BlueprintGraph", "KismetCompiler", "UMGEditor" });
		}
	}
}
