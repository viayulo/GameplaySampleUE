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
class SEquipmentRecoilPreviewPanel;
class UEquipmentRecoilProfile;
class UObject;
struct FPropertyChangedEvent;

/** Custom asset editor for UEquipmentRecoilProfile: Details on the left, live target & reticle preview on the right. */
class FEquipmentRecoilProfileEditorToolkit final
	: public FAssetEditorToolkit
	, public FSelfRegisteringEditorUndoClient
{
public:
	static const FName ToolkitFName;
	static const FName AppIdentifier;
	static const FName DetailsTabId;
	static const FName PreviewTabId;
	static const FName TogglePreviewToolbarEntryName;

	[[nodiscard]] static TSharedRef<FEquipmentRecoilProfileEditorToolkit> OpenEditor(
		EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InitToolkitHost,
		UEquipmentRecoilProfile* Profile,
		TOptional<EAssetOpenMethod> InOpenMethod = {});

	virtual ~FEquipmentRecoilProfileEditorToolkit() override;

	void InitProfileEditor(
		EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InitToolkitHost,
		UEquipmentRecoilProfile* Profile,
		TOptional<EAssetOpenMethod> InOpenMethod = {});

	void RefreshPreview();
	void TogglePreviewTab();
	[[nodiscard]] bool IsPreviewTabOpen() const;

	[[nodiscard]] TSharedPtr<SEquipmentRecoilPreviewPanel> GetPreviewPanel() const { return PreviewPanel; }
	[[nodiscard]] UEquipmentRecoilProfile* GetProfile() const { return RecoilProfile.Get(); }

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

	TWeakObjectPtr<UEquipmentRecoilProfile> RecoilProfile;
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SEquipmentRecoilPreviewPanel> PreviewPanel;
	FDelegateHandle ObjectPropertyChangedHandle;
	FDelegateHandle ObjectModifiedHandle;
	FTSTicker::FDelegateHandle CurveRefreshHandle;
};
