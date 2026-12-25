"""Run with Unreal's PythonScript commandlet. Preview by default, never overwrite."""

import argparse

import unreal


FOLDER = "/Game/Equipment/Materials"
NAME = "MF_EquipmentCamoLayer"
PATH = f"{FOLDER}/{NAME}"
LIB = unreal.MaterialEditingLibrary
ASSETS = unreal.EditorAssetLibrary


def build(function):
    def node(kind, x, y, **properties):
        expression = LIB.create_material_expression_in_function(function, kind, x, y)
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    def connect(source, target, pin="", output=""):
        if not LIB.connect_material_expressions(source, output, target, pin):
            raise RuntimeError(f"Cannot connect {source} {output} to {target} {pin}")

    base = node(unreal.MaterialExpressionFunctionInput, -1450, -400, input_name="BaseColor",
                input_type=unreal.FunctionInputType.FUNCTION_INPUT_VECTOR3, sort_priority=0)
    mask = node(unreal.MaterialExpressionFunctionInput, -1450, 220, input_name="PaintMask",
                input_type=unreal.FunctionInputType.FUNCTION_INPUT_SCALAR, sort_priority=1)
    tint = node(unreal.MaterialExpressionVectorParameter, -1450, -100,
                parameter_name="CamoTint", use_custom_primitive_data=True,
                primitive_data_index=0, default_value=unreal.LinearColor(1, 1, 1, 0))
    wear = node(unreal.MaterialExpressionScalarParameter, -1450, 480,
                parameter_name="Wear", use_custom_primitive_data=True, primitive_data_index=4)
    seed = node(unreal.MaterialExpressionScalarParameter, -340, 720,
                parameter_name="PatternSeed", use_custom_primitive_data=True, primitive_data_index=5)

    color = node(unreal.MaterialExpressionMultiply, -890, -180)
    connect(base, color, "A")
    connect(tint, color, "B", "RGB")
    coverage = node(unreal.MaterialExpressionMultiply, -890, 160)
    connect(tint, coverage, "A", "A")
    connect(mask, coverage, "B")
    remaining = node(unreal.MaterialExpressionOneMinus, -890, 450)
    connect(wear, remaining)
    opacity = node(unreal.MaterialExpressionMultiply, -650, 240)
    connect(coverage, opacity, "A")
    connect(remaining, opacity, "B")
    clamp = node(unreal.MaterialExpressionSaturate, -430, 240)
    connect(opacity, clamp)
    blend = node(unreal.MaterialExpressionLinearInterpolate, -170, -180)
    connect(base, blend, "A")
    connect(color, blend, "B")
    connect(clamp, blend, "Alpha")
    connect(blend, node(unreal.MaterialExpressionFunctionOutput, 100, -180,
                        output_name="Color", sort_priority=0))
    connect(seed, node(unreal.MaterialExpressionFunctionOutput, 100, 720,
                       output_name="PatternSeed", sort_priority=1))


def verify(function):
    if not isinstance(function, unreal.MaterialFunction):
        raise RuntimeError(f"Expected material function at {PATH}")
    inputs = {str(pin.get_editor_property("name")) for pin in LIB.get_material_function_inputs(function)}
    outputs = {str(pin.get_editor_property("name")) for pin in LIB.get_material_function_outputs(function)}
    if inputs != {"BaseColor", "PaintMask"} or outputs != {"Color", "PatternSeed"}:
        raise RuntimeError(f"Unexpected function pins {inputs} {outputs}")
    indices = {}
    for expr in LIB.get_material_function_expressions(function):
        if isinstance(expr, (unreal.MaterialExpressionVectorParameter, unreal.MaterialExpressionScalarParameter)):
            if expr.get_editor_property("use_custom_primitive_data"):
                indices[str(expr.get_editor_property("parameter_name"))] = expr.get_editor_property("primitive_data_index")
        elif not isinstance(expr, unreal.MaterialExpressionFunctionInput):
            connections = LIB.get_inputs_for_material_function_expression(function, expr)
            if not connections or not all(connections):
                raise RuntimeError(f"Unconnected expression in {PATH} {expr}")
    if indices != {"CamoTint": 0, "Wear": 4, "PatternSeed": 5}:
        raise RuntimeError(f"Unexpected primitive data mapping {indices}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true")
    mode.add_argument("--apply", action="store_true")
    mode.add_argument("--verify", action="store_true")
    args = parser.parse_args()

    if ASSETS.does_asset_exist(PATH):
        verify(ASSETS.load_asset(PATH))
        unreal.log(f"CamoGraph verified existing {PATH}, no changes")
        return
    if args.verify:
        raise RuntimeError(f"Missing {PATH}")
    graph = unreal.new_object(unreal.MaterialFunction)
    build(graph)
    verify(graph)
    unreal.log(f"CamoGraph preview validated for {PATH}")
    if not args.apply:
        return

    tools = unreal.AssetToolsHelpers.get_asset_tools()
    function = tools.create_asset(NAME, FOLDER, unreal.MaterialFunction, unreal.MaterialFunctionFactoryNew())
    if not function:
        raise RuntimeError(f"Could not create {PATH}")
    build(function)
    LIB.update_material_function(function)
    verify(function)
    if not ASSETS.save_loaded_asset(function, only_if_is_dirty=True):
        raise RuntimeError(f"Could not save {PATH}")
    unreal.log(f"CamoGraph saved {PATH}")


if __name__ == "__main__":
    main()
