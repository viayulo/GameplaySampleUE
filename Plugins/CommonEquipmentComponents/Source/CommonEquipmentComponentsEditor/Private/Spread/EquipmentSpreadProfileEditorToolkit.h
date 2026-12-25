#pragma once

#include "AssetDefinition.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "EditorUndoClient.h"
#include "Internationalization/Text.h"
#include "Math/Color.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Toolkits/IToolkit.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FSpawnTabArgs;
class FTabManager;
class IDetailsView;
class IToolkitHost;
class SDockTab;
class SEquipmentSpreadPreviewPanel;
class UEquipmentSpreadProfile;
class UObject;
struct FPropertyChangedEvent;

/** Custom asset editor for UEquipmentSpreadProfile: Details on the left, live spread cone & reticle preview on the right. */
class FEquipmentSpreadProfileEditorToolkit final
	: public FAssetEditorToolkit
	, public FSelfRegisteringEditorUndoClient
{
public:
	static const FName ToolkitFName;
	static const FName AppIdentifier;
	static const FName DetailsTabId;
	static const FName PreviewTabId;
	static const FName TogglePreviewToolbarEntryName;

	[[nodiscard]] static TSharedRef<FEquipmentSpreadProfileEditorToolkit> OpenEditor(
		EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InitToolkitHost,
		UEquipmentSpreadProfile* Profile,
		TOptional<EAssetOpenMethod> InOpenMethod = {});

	virtual ~FEquipmentSpreadProfileEditorToolkit() override;

	void InitProfileEditor(
		EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InitToolkitHost,
		UEquipmentSpreadProfile* Profile,
		TOptional<EAssetOpenMethod> InOpenMethod = {});

	void RefreshPreview();
	void TogglePreviewTab();
	[[nodiscard]] bool IsPreviewTabOpen() const;

	[[nodiscard]] TSharedPtr<SEquipmentSpreadPreviewPanel> GetPreviewPanel() const { return PreviewPanel; }
	[[nodiscard]] UEquipmentSpreadProfile* GetProfile() const { return SpreadProfile.Get(); }

	// FAssetEditorToolkit
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	[[nodiscard]] virtual FName GetToolkitFName() const override;
	[[nodiscard]] virtual FText GetBaseToolkitName() const override;
	[[nodiscard]] virtual FString GetWorldCentricTabPrefix() const override;
	[[nodiscard]] virtual FLinearColor GetWorldCentricTabColorScale() const override;
	virtual void SetupReadOnlyMenuProfiles(FReadOnlyAssetEditorCustomization& OutReadOnlyCustomization) override;

	// FEditorUndoClient
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;

private:
	void RegisterToolbar();
	[[nodiscard]] TSharedRef<SDockTab> SpawnTab_Details(const FSpawnTabArgs& Args);
	[[nodiscard]] TSharedRef<SDockTab> SpawnTab_Preview(const FSpawnTabArgs& Args);
	[[nodiscard]] bool IsPropertyEditingEnabled() const;
	[[nodiscard]] bool ReferencesCurveObject(const UObject* Candidate) const;

	void HandleFinishedChangingProperties(const FPropertyChangedEvent& PropertyChangedEvent);
	void HandleObjectPropertyChanged(UObject* ObjectBeingModified, FPropertyChangedEvent& PropertyChangedEvent);
	void HandleObjectModified(UObject* Object);
	[[nodiscard]] bool RefreshAfterCurveEdit(float DeltaTime);

	TWeakObjectPtr<UEquipmentSpreadProfile> SpreadProfile;
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SEquipmentSpreadPreviewPanel> PreviewPanel;
	FDelegateHandle ObjectPropertyChangedHandle;
	FDelegateHandle ObjectModifiedHandle;
	FTSTicker::FDelegateHandle CurveRefreshHandle;
};
