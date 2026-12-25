"""Run with python Tools/test_equipment_ownership.py. This is a source guard, not a C++ parser.

Check component, trigger strategy and Local system implementations, including inline
methods. Global systems may share their files. Macros and calls through unrelated
helpers still require code review.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PLUGINS = ("GameplayModularEquipment", "CommonEquipmentComponents")
BASES = {"FEquipmentComponent", "FEquipmentLocalSystem", "FEquipmentTriggerMode"}
NON_CODE = re.compile(r'''//[^\n]*|/\*.*?\*/|R"(\w*)\(.*?\)\1"|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*' ''', re.S | re.X)
DECLARATION = re.compile(
    r"\b(?:struct|class)\s+(?:\w+_API\s+)?(\w+)\s*(?:final\s*)?"
    r"(?::\s*(?:public\s+)?(\w+)[^;{}]*)?\s*\{"
)
# Keep parentheses balanced so "if (FComponent::Enabled()) {" is not a method definition.
METHOD = re.compile(r"\b(\w+)\s*::\s*~?\w+\s*\((?:[^;{}()]|\([^;{}()]*\))*\)\s*(?:const\s*)?(?:noexcept\s*)?\{")
RULES = {
    "owner or instance lookup": r"Get(?:Owner|OwnerPawn|OwnerActor|Outer|TypedOuter|EquipmentInstance|"
                                r"OwningManager|RootInstance|ParentInstance|ExecutionHostInstance|SlotInstance|Definition)",
    "live context member": r"(?:Context|Ctx|Call)\s*(?:\.|->)\s*(?:Instance|Manager|Owner|Pawn|World|Actor|Definition)",
    "live object handle": r"(?:AActor|APawn|AController|APlayerController|UActorComponent|UGameInstance)(?=\s*[*&])|"
                          r"T(?:Weak|Soft)?ObjectPtr\s*<\s*(?:AActor|APawn|AController|APlayerController|UActorComponent|UGameInstance)",
    "foreign state access": r"Find(?:Effective)?Component\w*|FindStateForComponent|GetComponentAt|"
                            r"Get(?:Mutable)?(?:Local|Replicated)StateView|GetResolvedGlobalSystem",
    "integration access": r"UEquipment(?:Instance|Definition|ManagerComponent|GlobalSystem\w*)|"
                          r"FEquipment(?:GlobalContext|GlobalDebugContext|ComponentDispatcher)",
    "external service": r"GWorld|GEngine|GEditor|UWorld|UGameplayStatics|UAssetManager|FModuleManager|"
                        r"UAbilitySystem\w*|U\w*Subsystem|GetWorld|GetSubsystem|GetGameInstance|GetWorldFromContextObject|"
                        r"GetMutableDefault|SpawnActor|NewObject|LoadObject|LoadSynchronous|RequestAsyncLoad",
    "callback or side effect": r"TFunction(?:Ref)?|TUniqueFunction|AddUObject|BindUObject|BindLambda|AddLambda|"
                               r"Broadcast|ExecuteIfBound|AsyncTask|SetTimer",
}
CHECKS = {reason: re.compile(rf"\b(?:{pattern})\b") for reason, pattern in RULES.items()}
VALUE_TYPES = {
    "FEquipmentLocalScratch", "FEquipmentLocalArgument", "FEquipmentLocalCall", "FEquipmentLocalEvent", "FEquipmentLocalSignal",
    "FEquipmentComponentDebugContext", "FEquipmentTriggerInput", "FEquipmentTriggerOutput",
}
ACCESS = re.compile(r"\b(public|private|protected)\s*:")
LIVE_HANDLE = re.compile(
    r"\b(?:T(?:Weak|Soft|Strong)?ObjectPtr|TObjectKey|FObjectKey|FDelegateHandle|FGameplayAbilitySpecHandle|"
    r"TFunction(?:Ref)?|TUniqueFunction|UEquipmentInstance|UEquipmentManagerComponent|FEquipmentGlobalContext)\b"
    r"|\b[UA][A-Z]\w*\s*[*&]"
)
VALUE_MEMBER = re.compile(r"\b(F[A-Z]\w*)\s*(?:>\s*)?\s+\w+\s*(?=[{;=])")


def scope_end(code, start):
    depth = 1
    for brace in re.compile(r"[{}]").finditer(code, start):
        depth += 1 if brace[0] == "{" else -1
        if not depth:
            return brace.start()
    raise AssertionError(f"Unclosed scope near {code[start:start + 60]!r}")


# Native fields, including FDelegateHandle, do not appear in UScriptStruct reflection.
# Follow private and nested records too, including types declared in implementation files.
LOCAL_VALUES = {"FEquipmentLocalReadModel", "FEquipmentStagePayload", "FEquipmentSignalPayload"}
NATIVE_MEMBER_TYPE = re.compile(r"\bF[A-Z]\w*\b")


def audit_local_values(clean, sources, parents):
    scopes = {}
    for path, code in clean.items():
        for decl in DECLARATION.finditer(code):
            if decl[1].startswith("F"):
                scopes.setdefault(decl[1], []).append((path, decl.end(), scope_end(code, decl.end())))
    values = set(LOCAL_VALUES)
    while derived := {n for n, base in parents.items() if base in values and n not in values}:
        values.update(derived)
    seen = set()
    while values:
        owner = values.pop()
        if owner in seen:
            continue
        seen.add(owner)
        if base := parents.get(owner):
            values.add(base)
        for path, start, end in scopes.get(owner, []):
            # Value-only declarations should expose no way to retain a live handle.
            values.update(NATIVE_MEMBER_TYPE.findall(clean[path], start, end))
            for match in LIVE_HANDLE.finditer(clean[path], start, end):
                line = sources[path].count("\n", 0, match.start()) + 1
                yield f"{path}:{line}: Local value {owner} contains a live handle ({match[0]})"


def audit(sources):
    # Keep offsets intact so failures point at the original file and line.
    clean = {path: NON_CODE.sub(lambda m: " " * len(m[0]), code) for path, code in sources.items()}
    parents = {m[1]: m[2] for code in clean.values() for m in DECLARATION.finditer(code)}
    yield from audit_local_values(clean, sources, parents)
    kinds = {name: name for name in BASES}
    while derived := {name: kinds[base] for name, base in parents.items() if base in kinds and name not in kinds}:
        kinds.update(derived)
    components = [name for name, base in kinds.items() if base == "FEquipmentComponent"]
    # Follow public value members so wrapping an owner pointer in a snapshot cannot hide it.
    # Integration handles may be held privately for Global friends. Inspect public methods too.
    values = set(VALUE_TYPES)
    state_types = {"FEquipmentComponentState"}
    while derived := {n for n, base in parents.items() if base in state_types and n not in state_types}:
        state_types.update(derived)
    values.update(state_types)
    public_scopes = {}
    for path, code in clean.items():
        # A private integration record or an opaque type defined only in a .cpp is not
        # part of the public state API. Its use inside a component is still checked below.
        if "Private" in Path(path).parts or Path(path).suffix == ".cpp":
            continue
        for scope in DECLARATION.finditer(code):
            if not scope[1].startswith("F"):
                continue
            start = scope.end()
            end = scope_end(code, start)
            visible = code.startswith("struct", scope.start())
            sections = []
            for access in ACCESS.finditer(code, start, end):
                if visible:
                    sections.append((start, access.start()))
                visible = access[1] == "public"
                start = access.end()
            if visible:
                sections.append((start, end))
            public_scopes[scope[1]] = (path, sections)
    while True:
        added = set()
        for owner in values & public_scopes.keys():
            path, sections = public_scopes[owner]
            for start, end in sections:
                added.update(member[1] for member in VALUE_MEMBER.finditer(clean[path], start, end))
        if added <= values:
            break
        values.update(added)
    for owner in sorted(values & public_scopes.keys()):
        path, sections = public_scopes[owner]
        for start, end in sections:
            for match in LIVE_HANDLE.finditer(clean[path], start, end):
                line = sources[path].count("\n", 0, match.start()) + 1
                yield f"{path}:{line}: {owner} exposes a live handle ({match[0]})"
    sibling = re.compile(r"\b(?:" + "|".join(components) + r"|FEquipmentComponent_\w+|FComponent(?:Local)?State_\w+)\b")

    for path, code in clean.items():
        for pattern in (DECLARATION, METHOD):
            for scope in pattern.finditer(code):
                owner = scope[1]
                if owner not in kinds:
                    continue
                start = scope.end() if pattern is DECLARATION else scope.start()
                end = scope_end(code, scope.end())
                for reason, check in [*CHECKS.items(), ("foreign component", sibling)]:
                    for match in check.finditer(code, start, end):
                        if check is sibling:
                            if match[0] == owner or match[0] == "FEquipmentComponent":
                                continue
                            if match[0].startswith("FComponent") and owner == "FEquipmentComponent_" + match[0].split("_", 1)[1]:
                                continue
                            # A Local system declares its inputs by component type.
                            if (kinds[owner] == "FEquipmentLocalSystem" and match[0] in components
                                    and re.match(r"\s*::\s*StaticStruct\s*\(", code[match.end():])):
                                continue
                        line = sources[path].count("\n", 0, match.start()) + 1
                        yield f"{path}:{line}: {owner} uses {reason} ({match[0]})"


class EquipmentOwnershipTests(unittest.TestCase):
    def test_follows_public_values_but_excludes_private_integration_storage(self):
        code = """struct FView { TWeakObjectPtr<UEquipmentInstance> Root; };
        struct FStorage : public FEquipmentComponentState {
            TArray<FView> Views;
        private:
            TWeakObjectPtr<AActor> Receiver;
        public:
            APawn* GetPawn() const;
        };"""
        errors = list(audit({"Snapshot.h": code}))
        self.assertTrue(any("FView exposes" in error for error in errors), errors)
        self.assertTrue(any("APawn*" in error for error in errors), errors)
        self.assertFalse(any("Snapshot.h:4:" in error for error in errors), errors)

    def test_private_integration_handles_do_not_leak_through_the_public_definition(self):
        files = {
            "Public/State.h": """struct FState : public FEquipmentComponentState { TWeakPtr<FMount> Token; };
            struct FGlobalView : public FEquipmentComponentDebugContext { UEquipmentInstance& Item; };""",
            "Private/Mount.cpp": "struct FMount { TWeakObjectPtr<AActor> Receiver; };",
            "Private/PrivateState.h": "struct FBindings : public FEquipmentComponentState { FDelegateHandle Hook; };",
        }
        self.assertEqual(list(audit(files)), [])

    def test_native_payload_handles_in_private_nested_records(self):
        for base in LOCAL_VALUES:
            files = {
                "Private/Native.cpp": "struct FPrivateData { private: FDelegateHandle Callback; };",
                "Public/Game.h": f"struct FGamePayload : public {base} {{}};"
                    "struct FGameExtension final : public FGamePayload { TMap<FName, TArray<FPrivateData>> Data; };",
            }
            errors = list(audit(files))
            self.assertEqual(len(errors), 1, errors)
            self.assertIn("FPrivateData contains a live handle (FDelegateHandle)", errors[0])

    def test_ai_isolation(self):
        core, common = PLUGINS
        roots = ROOT / "Plugins"
        base = roots / common / "Source"
        for module in (roots / core / "Source" / core, base / common, base / "CommonEquipmentUI",
                       base / "CommonEquipmentProjectile", base / "CommonEquipmentAI"):
            ai = module.name == "CommonEquipmentAI"
            forbidden = (common, "GameplayAbilities", "GameplayModularEquipmentGAS", "EnhancedInput",
                         "ModelViewViewModel", "Slate", "UMG", "MassGameplay") if ai else ("AIModule", "StateTree")
            rules = (module / (module.name + ".Build.cs")).read_text()
            for name in forbidden:
                self.assertNotIn(f'"{name}', rules, module)
            if ai:
                # Also catch a direct include of a public header with no module prefix.
                banned_headers = {p.name for p in (base / common / "Public").rglob("*.h")}
                include_rule = r"(?:GameplayAbility|AbilitySystem|EnhancedInput|EquipmentGAS)"
            else:
                banned_headers = set()
                include_rule = r"(?:StateTree|AIController|AIModule|AISystem)"
            for source in module.rglob("*"):
                if source.suffix in {".cpp", ".h", ".inl"}:
                    for header in re.findall(r'^\s*#include\s+[<"]([^">]+)', source.read_text(encoding="utf-8-sig"), re.M):
                        self.assertNotIn(Path(header).name, banned_headers, source)
                        self.assertNotRegex(header, include_rule, source)

    def test_runtime_sources(self):
        sources = {}
        for plugin in PLUGINS:
            folder = ROOT / "Plugins" / plugin / "Source"
            self.assertTrue(folder.is_dir(), str(folder))
            for path in sorted(folder.rglob("*")):
                if path.suffix in {".cpp", ".h", ".inl"} and "Tests" not in path.parts:
                    sources[path.relative_to(ROOT)] = path.read_text(encoding="utf-8-sig")
        violations = list(audit(sources))
        self.assertFalse(violations, "\n" + "\n".join(violations))

    def test_rejects_live_handles_and_cross_component_state(self):
        code = """struct FCustom : public FEquipmentComponent {
            APawn* CachedOwner;
            void Read(const FEquipmentGlobalContext& Context) { Context.Instance.Mutate(); }
            void Write(FComponentState_Resource& Other) { Other.Amount = 0; }
        };"""
        errors = "\n".join(audit({"Actions.h": code}))
        for expected in ("(APawn)", "(FEquipmentGlobalContext)", "(Context.Instance)", "(FComponentState_Resource)"):
            self.assertIn(expected, errors)

    def test_reports_inline_and_out_of_line_methods(self):
        files = {
            "Actions.h": """struct FAction : public FEquipmentComponent {
                void Bad() { if (true) { GetOwner(); } }
            };
            struct FStep final : public FEquipmentLocalSystem {};""",
            "Actions.cpp": """void FStep::Evaluate(FEquipmentLocalCall& Call) const {
                GetEquipmentInstance();
                GEngine->GetSubsystem<UExample>();
                FAction::Bad();
            }""",
        }
        errors = "\n".join(audit(files))
        for expected in ("Actions.h:2: FAction", "Actions.cpp:2: FStep", "(GEngine)", "(GetSubsystem)", "(FAction)"):
            self.assertIn(expected, errors)

    def test_allows_owned_state_declared_inputs_and_neighboring_integrations(self):
        code = """struct FEquipmentComponent_Test : public FEquipmentComponent {
            TSubclassOf<AActor> ActorClass;
            void Update(FComponentState_Test& State) { State.Count++; } // GetWorld()
        };
        struct FStep : public FEquipmentLocalSystem {};
        void FStep::DescribeInputs() const {
            Register(FEquipmentComponent_Test::StaticStruct());
            Log("} GetOwner()"); /* GetEquipmentInstance() */
        }
        void UEquipmentGlobalSystem_Test::Run() {
            if (FEquipmentComponent_Test::Enabled()) { GetWorld(); }
        }"""
        self.assertEqual(list(audit({"Shared.cpp": code})), [])


if __name__ == "__main__":
    unittest.main()
