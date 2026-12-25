import sys
import unreal


def _unpack_bool_and_list(result):
    if isinstance(result, tuple):
        return bool(result[0]), list(result[1])
    if result is None:
        return False, []
    return True, list(result)


def main() -> int:
    apply_changes = "--apply" in sys.argv
    dry_run = not apply_changes

    mode_label = "APPLY" if apply_changes else "DRY-RUN"
    unreal.log(f"[GameplayMassProjectile] Running generate_sample_content.py ({mode_label})")

    ok, report = _unpack_bool_and_list(unreal.ProjectileEditorToolsLibrary.generate_sample_content(dry_run))
    for line in report:
        unreal.log(f"[GameplayMassProjectile] {line}")

    if not ok:
        unreal.log_error("[GameplayMassProjectile] generate_sample_content failed.")
        return 1

    if apply_changes:
        val_ok, errors = _unpack_bool_and_list(unreal.ProjectileEditorToolsLibrary.validate_sample_content())
        for err in errors:
            unreal.log_error(f"[GameplayMassProjectile] Validation error: {err}")
        if not val_ok:
            unreal.log_error("[GameplayMassProjectile] Sample content validation failed.")
            return 1
        unreal.log("[GameplayMassProjectile] All generated sample configs validated successfully.")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
