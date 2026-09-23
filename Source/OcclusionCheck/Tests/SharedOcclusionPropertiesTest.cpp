// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/BakedOcclusionCheckComponent.h"
#include "Components/ProbeOcclusionCheckComponent.h"
#include "Components/RuntimeOcclusionCheckComponent.h"
#include "Components/TraceOcclusionCheckComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA

namespace
{
	static const TCHAR* const SharedPropertyNames[] = {
		TEXT("SampleInterval"),
		TEXT("SmoothingSpeed"),
		TEXT("EnclosedThreshold"),
		TEXT("OpenThreshold"),
		TEXT("bShowDebug"),
		TEXT("OcclusionRatio"),
		TEXT("bIsEnclosed"),
	};

	/** Returns GetMetaData(Key) if present, or an empty string if the key is absent, so callers can compare with plain string equality. */
	FString GetMetaDataOrEmpty(const FProperty* Property, const TCHAR* Key)
	{
		return Property->HasMetaData(Key) ? Property->GetMetaData(Key) : FString();
	}
}

/**
 * Covers the 7 properties (SampleInterval, SmoothingSpeed, EnclosedThreshold, OpenThreshold, bShowDebug,
 * OcclusionRatio, bIsEnclosed) that URuntimeOcclusionCheckComponent, UBakedOcclusionCheckComponent,
 * UTraceOcclusionCheckComponent, and UProbeOcclusionCheckComponent each declare independently rather than
 * share. Because they are not shared, editing one component's ClampMin/ClampMax metadata, default value, or
 * exposure flags for only that component still compiles cleanly and produces no warning. The class comments
 * on UTraceOcclusionCheckComponent and UProbeOcclusionCheckComponent tell readers these defaults match the
 * other components, so a change to only one component silently makes that comment a lie. This test does not
 * hardcode any of the numbers above; it checks the 4 classes against URuntimeOcclusionCheckComponent as the
 * reference, so a deliberate, coordinated retuning of all 4 still passes and only a lone outlier fails.
 * Resolving the underlying duplication (shared base class or helper) is a separate design decision tracked
 * in TODO.md; this test is a safety net that does not preempt that decision.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedOcclusionPropertiesTest, "OcclusionCheck.SharedOcclusionProperties",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSharedOcclusionPropertiesTest::RunTest(const FString& Parameters)
{
	UClass* const ReferenceClass = URuntimeOcclusionCheckComponent::StaticClass();

	UClass* const ComponentClasses[] = {
		URuntimeOcclusionCheckComponent::StaticClass(),   // reference
		UBakedOcclusionCheckComponent::StaticClass(),
		UTraceOcclusionCheckComponent::StaticClass(),
		UProbeOcclusionCheckComponent::StaticClass(),
	};

	constexpr EPropertyFlags ExposureFlags = CPF_Edit | CPF_EditConst | CPF_BlueprintVisible | CPF_BlueprintReadOnly | CPF_DisableEditOnInstance | CPF_DisableEditOnTemplate;

	for (const TCHAR* PropertyName : SharedPropertyNames)
	{
		FProperty* const ReferenceProperty = FindFProperty<FProperty>(ReferenceClass, PropertyName);
		if (!ReferenceProperty)
		{
			AddError(FString::Printf(TEXT("%s: reference property not found on %s"), PropertyName, *ReferenceClass->GetName()));
			continue;
		}

		UObject* const ReferenceCDO = ReferenceClass->GetDefaultObject();

		for (UClass* const ComponentClass : ComponentClasses)
		{
			if (ComponentClass == ReferenceClass)
			{
				continue;
			}

			FProperty* const Property = FindFProperty<FProperty>(ComponentClass, PropertyName);

			{
				// Existence: this component must still declare the shared property at all.
				const bool bPropertyExists = Property != nullptr;
				TestTrue(FString::Printf(TEXT("%s: %s exists (this component alone is missing a shared property)"), *ComponentClass->GetName(), PropertyName), bPropertyExists);
			}

			if (!Property)
			{
				continue;
			}

			{
				// Type: the underlying FProperty subclass (e.g. FFloatProperty vs FBoolProperty) must match.
				TestTrue(FString::Printf(TEXT("%s: %s has the same property type as the reference"), *ComponentClass->GetName(), PropertyName), Property->GetClass() == ReferenceProperty->GetClass());
			}

			{
				// Exposure flags: EditAnywhere/BlueprintReadWrite/BlueprintReadOnly etc. must match the reference.
				const bool bExposureFlagsMatch = (Property->PropertyFlags & ExposureFlags) == (ReferenceProperty->PropertyFlags & ExposureFlags);
				TestTrue(FString::Printf(TEXT("%s: %s has the same exposure flags as the reference"), *ComponentClass->GetName(), PropertyName), bExposureFlagsMatch);
			}

			{
				// Metadata: ClampMin/ClampMax/Category presence and value must match the reference.
				static const TCHAR* const MetaKeys[] = { TEXT("ClampMin"), TEXT("ClampMax"), TEXT("Category") };
				for (const TCHAR* MetaKey : MetaKeys)
				{
					const bool bReferenceHasMeta = ReferenceProperty->HasMetaData(MetaKey);
					const bool bPropertyHasMeta = Property->HasMetaData(MetaKey);
					TestTrue(FString::Printf(TEXT("%s: %s has the same %s presence as the reference"), *ComponentClass->GetName(), PropertyName, MetaKey), bReferenceHasMeta == bPropertyHasMeta);

					const FString ReferenceMetaValue = GetMetaDataOrEmpty(ReferenceProperty, MetaKey);
					const FString PropertyMetaValue = GetMetaDataOrEmpty(Property, MetaKey);
					TestEqual(FString::Printf(TEXT("%s: %s %s value matches the reference"), *ComponentClass->GetName(), PropertyName, MetaKey), PropertyMetaValue, ReferenceMetaValue);
				}
			}

			{
				// Default value: the CDO's value must match the reference CDO's value.
				UObject* const CDO = ComponentClass->GetDefaultObject();
				if (FFloatProperty* const ReferenceFloatProperty = CastField<FFloatProperty>(ReferenceProperty))
				{
					if (FFloatProperty* const FloatProperty = CastField<FFloatProperty>(Property))
					{
						const float ReferenceValue = ReferenceFloatProperty->GetPropertyValue_InContainer(ReferenceCDO);
						const float Value = FloatProperty->GetPropertyValue_InContainer(CDO);
						TestTrue(FString::Printf(TEXT("%s: %s default value matches the reference"), *ComponentClass->GetName(), PropertyName), Value == ReferenceValue);
					}
				}
				else if (FBoolProperty* const ReferenceBoolProperty = CastField<FBoolProperty>(ReferenceProperty))
				{
					if (FBoolProperty* const BoolProperty = CastField<FBoolProperty>(Property))
					{
						const bool bReferenceValue = ReferenceBoolProperty->GetPropertyValue_InContainer(ReferenceCDO);
						const bool bValue = BoolProperty->GetPropertyValue_InContainer(CDO);
						TestTrue(FString::Printf(TEXT("%s: %s default value matches the reference"), *ComponentClass->GetName(), PropertyName), bValue == bReferenceValue);
					}
				}
				else
				{
					AddError(FString::Printf(TEXT("%s: unsupported property type for default value comparison"), PropertyName));
				}
			}
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA
