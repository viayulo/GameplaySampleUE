#include "Recoil/EquipmentRecoilProfileEditorToolkit.h"

#include "Curves/CurveFloat.h"
#include "DetailsViewArgs.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Docking/WorkspaceItem.h"
#include "Framework/MultiBox/MultiBoxDefs.h"
#include "IDetailsView.h"
#include "Internationalization/Internationalization.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "Recoil/SEquipmentRecoilPreviewPanel.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "Toolkits/IToolkitHost.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "EquipmentRecoilProfileEditor"

const FName FEquipmentRecoilProfileEditorToolkit::ToolkitFName{ TEXT("EquipmentRecoilProfileEditor") };
const FName FEquipmentRecoilProfileEditorToolkit::AppIdentifier{ TEXT("EquipmentRecoilProfileEditorApp") };
const FName FEquipmentRecoilProfileEditorToolkit::DetailsTabId{ TEXT("EquipmentRecoilProfileEditor_Details") };
const FName FEquipmentRecoilProfileEditorToolkit::PreviewTabId{ TEXT("EquipmentRecoilProfileEditor_Preview") };
const FName FEquipmentRecoilProfileEditorToolkit::TogglePreviewToolbarEntryName{ TEXT("ToggleRecoilPreview") };

TSharedRef<FEquipmentRecoilProfileEditorToolkit> FEquipmentRecoilProfileEditorToolkit::OpenEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InitToolkitHost,
	UEquipmentRecoilProfile* const Profile,
	const TOptional<EAssetOpenMethod> InOpenMethod)
{
	const TSharedRef<FEquipmentRecoilProfileEditorToolkit> Editor{ MakeShared<FEquipmentRecoilProfileEditorToolkit>() };
	Editor->InitProfileEditor(Mode, InitToolkitHost, Profile, InOpenMethod);
	return Editor;
}

FEquipmentRecoilProfileEditorToolkit::~FEquipmentRecoilProfileEditorToolkit()
{
	FCoreUObjectDelegates::OnObjectModified.Remove(ObjectModifiedHandle);
	FTSTicker::RemoveTicker(CurveRefreshHandle);
	if (ObjectPropertyChangedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
		ObjectPropertyChangedHandle.Reset();
	}
	DetailsView.Reset();
	PreviewPanel.Reset();
}

void FEquipmentRecoilProfileEditorToolkit::InitProfileEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InitToolkitHost,
	UEquipmentRecoilProfile* const Profile,
	const TOptional<EAssetOpenMethod> InOpenMethod)
{
	RecoilProfile = Profile;
	if (Profile)
	{
		Profile->SetFlags(RF_Transactional);
	}

	FPropertyEditorModule& PropertyEditorModule{ FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")) };
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bUpdatesFromSelection = false;
	DetailsViewArgs.bLockable = false;
	DetailsViewArgs.bAllowSearch = true;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.ViewIdentifier = DetailsTabId;

	DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	DetailsView->SetIsPropertyEditingEnabledDelegate(
		FIsPropertyEditingEnabled::CreateSP(this, &FEquipmentRecoilProfileEditorToolkit::IsPropertyEditingEnabled));
	DetailsView->OnFinishedChangingProperties().AddSP(
		this, &FEquipmentRecoilProfileEditorToolkit::HandleFinishedChangingProperties);
	DetailsView->SetObject(Profile);

	PreviewPanel = SNew(SEquipmentRecoilPreviewPanel)
		.RecoilProfile(RecoilProfile);

	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(
		this, &FEquipmentRecoilProfileEditorToolkit::HandleObjectPropertyChanged);
	ObjectModifiedHandle = FCoreUObjectDelegates::OnObjectModified.AddSP(
		this, &FEquipmentRecoilProfileEditorToolkit::HandleObjectModified);

	const TSharedRef<FTabManager::FLayout> StandaloneDefaultLayout =
		FTabManager::NewLayout(TEXT("Standalone_EquipmentRecoilProfileEditor_Layout_v1"))
		->AddArea
		(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Vertical)
			->Split
			(
				FTabManager::NewSplitter()
				->SetOrientation(Orient_Horizontal)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.38f)
					->AddTab(DetailsTabId, ETabState::OpenedTab)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.62f)
					->AddTab(PreviewTabId, ETabState::OpenedTab)
				)
			)
		);

	RegisterToolbar();

	constexpr bool bCreateDefaultStandaloneMenu{ true };
	constexpr bool bCreateDefaultToolbar{ true };
	InitAssetEditor(Mode, InitToolkitHost, AppIdentifier, StandaloneDefaultLayout,
		bCreateDefaultStandaloneMenu, bCreateDefaultToolbar, Profile, false, false, InOpenMethod);

	RegenerateMenusAndToolbars();
}

void FEquipmentRecoilProfileEditorToolkit::RegisterToolbar()
{
	UToolMenus* const ToolMenus{ UToolMenus::Get() };
	if (!ToolMenus)
	{
		return;
	}

	RegisterDefaultToolBar();

	FName ParentName;
	const FName ToolbarName{ GetToolMenuToolbarName(ParentName) };
	if (ToolMenus->IsMenuRegistered(ToolbarName))
	{
		return;
	}

	UToolMenu* const Menu{ ToolMenus->RegisterMenu(ToolbarName, ParentName, EMultiBoxType::SlimHorizontalToolBar) };
	FToolMenuSection& Section{ Menu->FindOrAddSection(TEXT("Asset")) };
	Section.AddDynamicEntry(TEXT("RecoilPreviewToggle"), FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
	{
		const UAssetEditorToolkitMenuContext* const MenuContext{ InSection.FindContext<UAssetEditorToolkitMenuContext>() };
		const TSharedPtr<FAssetEditorToolkit> BaseToolkit{ MenuContext ? MenuContext->Toolkit.Pin() : nullptr };
		if (!BaseToolkit.IsValid() || BaseToolkit->GetToolkitFName() != ToolkitFName)
		{
			return;
		}

		const TWeakPtr<FEquipmentRecoilProfileEditorToolkit> WeakToolkit{
			StaticCastSharedPtr<FEquipmentRecoilProfileEditorToolkit>(BaseToolkit) };

		const FUIAction Action{
			FExecuteAction::CreateLambda([WeakToolkit]()
			{
				if (const TSharedPtr<FEquipmentRecoilProfileEditorToolkit> Toolkit{ WeakToolkit.Pin() })
				{
					Toolkit->TogglePreviewTab();
				}
			}),
			FCanExecuteAction{},
			FIsActionChecked::CreateLambda([WeakToolkit]() -> bool
			{
				const TSharedPtr<FEquipmentRecoilProfileEditorToolkit> Toolkit{ WeakToolkit.Pin() };
				return Toolkit.IsValid() && Toolkit->IsPreviewTabOpen();
			})
		};

		InSection.AddEntry(FToolMenuEntry::InitToolBarButton(
			TogglePreviewToolbarEntryName,
			Action,
			LOCTEXT("ToolbarPreviewLabel", "Recoil Preview"),
			LOCTEXT("ToolbarPreviewTooltip", "Open, focus, or close the Recoil Preview tab."),
			FSlateIcon{ FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Viewports") },
			EUserInterfaceActionType::ToggleButton));
	}));
}

void FEquipmentRecoilProfileEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(
		LOCTEXT("WorkspaceMenu_RecoilProfileEditor", "Equipment Recoil Profile Editor"));

	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

	InTabManager->RegisterTabSpawner(DetailsTabId,
		FOnSpawnTab::CreateSP(this, &FEquipmentRecoilProfileEditorToolkit::SpawnTab_Details))
		.SetDisplayName(LOCTEXT("DetailsTab", "Details"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon{ FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Details") })
		.SetReadOnlyBehavior(ETabReadOnlyBehavior::Custom);

	InTabManager->RegisterTabSpawner(PreviewTabId,
		FOnSpawnTab::CreateSP(this, &FEquipmentRecoilProfileEditorToolkit::SpawnTab_Preview))
		.SetDisplayName(LOCTEXT("PreviewTab", "Recoil Preview"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon{ FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Viewports") })
		.SetReadOnlyBehavior(ETabReadOnlyBehavior::Custom);
}

void FEquipmentRecoilProfileEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);

	InTabManager->UnregisterTabSpawner(DetailsTabId);
	InTabManager->UnregisterTabSpawner(PreviewTabId);
}

FName FEquipmentRecoilProfileEditorToolkit::GetToolkitFName() const
{
	return ToolkitFName;
}

FText FEquipmentRecoilProfileEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("AppLabel", "Equipment Recoil Profile Editor");
}

FString FEquipmentRecoilProfileEditorToolkit::GetWorldCentricTabPrefix() const
{
	return TEXT("EquipmentRecoilProfile ");
}

FLinearColor FEquipmentRecoilProfileEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor{ 0.82f, 0.55f, 0.18f, 0.5f };
}

void FEquipmentRecoilProfileEditorToolkit::SetupReadOnlyMenuProfiles(FReadOnlyAssetEditorCustomization& OutReadOnlyCustomization)
{
	OutReadOnlyCustomization.ToolbarPermissionList.AddAllowListItem(GetReadOnlyMenuProfileName(), TogglePreviewToolbarEntryName);
}

void FEquipmentRecoilProfileEditorToolkit::RefreshPreview()
{
	if (PreviewPanel.IsValid())
	{
		PreviewPanel->RefreshSimulation();
	}
}

void FEquipmentRecoilProfileEditorToolkit::TogglePreviewTab()
{
	if (!TabManager.IsValid())
	{
		return;
	}

	if (const TSharedPtr<SDockTab> ExistingTab{ TabManager->FindExistingLiveTab(PreviewTabId) })
	{
		if (ExistingTab->IsForeground())
		{
			ExistingTab->RequestCloseTab();
		}
		else
		{
			TabManager->TryInvokeTab(PreviewTabId);
		}
		return;
	}

	TabManager->TryInvokeTab(PreviewTabId);
}

bool FEquipmentRecoilProfileEditorToolkit::IsPreviewTabOpen() const
{
	return TabManager.IsValid() && TabManager->FindExistingLiveTab(PreviewTabId).IsValid();
}

void FEquipmentRecoilProfileEditorToolkit::PostUndo(const bool bSuccess)
{
	if (bSuccess)
	{
		RefreshPreview();
	}
}

void FEquipmentRecoilProfileEditorToolkit::PostRedo(const bool bSuccess)
{
	if (bSuccess)
	{
		RefreshPreview();
	}
}

TSharedRef<SDockTab> FEquipmentRecoilProfileEditorToolkit::SpawnTab_Details(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("DetailsTabLabel", "Details"))
		[
			DetailsView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FEquipmentRecoilProfileEditorToolkit::SpawnTab_Preview(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.Label(LOCTEXT("PreviewTabLabel", "Recoil Preview"))
		[
			PreviewPanel.ToSharedRef()
		];
}

bool FEquipmentRecoilProfileEditorToolkit::IsPropertyEditingEnabled() const
{
	return GetOpenMethod() == EAssetOpenMethod::Edit;
}

bool FEquipmentRecoilProfileEditorToolkit::ReferencesCurveObject(const UObject* const Candidate) const
{
	const UEquipmentRecoilProfile* const Profile{ RecoilProfile.Get() };
	if (!Profile || !Candidate || !Candidate->IsA<UCurveFloat>())
	{
		return false;
	}

	const auto AxisUsesCurve = [Candidate](const FEquipmentRecoilAxis& Axis) -> bool
	{
		return Axis.VariationDegreesByShot.ExternalCurve == Candidate
			|| Axis.KickProgress.ExternalCurve == Candidate
			|| Axis.StrengthByShot.ExternalCurve == Candidate;
	};
	const auto RecoveryUsesCurve = [Candidate](const FEquipmentRecoilRecovery& Recovery) -> bool
	{
		return Recovery.RecoveryRatioByShot.ExternalCurve == Candidate
			|| Recovery.RecoveryProgress.ExternalCurve == Candidate;
	};
	return AxisUsesCurve(Profile->Pitch)
		|| AxisUsesCurve(Profile->Yaw)
		|| RecoveryUsesCurve(Profile->Recovery)
		|| RecoveryUsesCurve(Profile->VerticalRecovery)
		|| RecoveryUsesCurve(Profile->HorizontalRecovery);
}

void FEquipmentRecoilProfileEditorToolkit::HandleFinishedChangingProperties(const FPropertyChangedEvent& PropertyChangedEvent)
{
	RefreshPreview();
}

void FEquipmentRecoilProfileEditorToolkit::HandleObjectPropertyChanged(
	UObject* const ObjectBeingModified, FPropertyChangedEvent& PropertyChangedEvent)
{
	if (ObjectBeingModified && ObjectBeingModified == RecoilProfile.Get())
	{
		RefreshPreview();
	}
	else
	{
		HandleObjectModified(ObjectBeingModified);
	}
}

void FEquipmentRecoilProfileEditorToolkit::HandleObjectModified(UObject* const Object)
{
	// Rich curve key deletion calls Modify before changing the keys and can skip PostEditChangeProperty.
	// Coalesce both notifications and read the curve after the editor has finished the edit.
	if (!CurveRefreshHandle.IsValid() && ReferencesCurveObject(Object))
	{
		CurveRefreshHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateSP(this, &FEquipmentRecoilProfileEditorToolkit::RefreshAfterCurveEdit));
	}
}

bool FEquipmentRecoilProfileEditorToolkit::RefreshAfterCurveEdit(float)
{
	CurveRefreshHandle.Reset();
	RefreshPreview();
	return false;
}

#undef LOCTEXT_NAMESPACE
