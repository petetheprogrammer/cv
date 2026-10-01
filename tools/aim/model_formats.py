"""Explicit export contracts shared by Apollo's supported detection families."""
from pathlib import Path


def output_contract(model):
    from ultralytics.nn.modules.head import Detect
    if model.task != 'detect' or not isinstance(model.model.model[-1], Detect):
        raise ValueError('Choose a supported Ultralytics YOLO detection checkpoint. Segmentation, pose and classification models cannot drive this detector.')
    head = model.model.model[-1]
    if getattr(head, 'xyxy', False) and not head.end2end:
        raise ValueError('This raw detection head uses unsupported corner coordinates.')
    return 'yolo-end2end' if head.end2end else 'yolov8'


def validate_export(path, contract, classes, size):
    import onnx
    model = onnx.load(str(path))
    onnx.checker.check_model(model)
    def shape(value):
        return [d.dim_value if d.HasField('dim_value') else None for d in value.type.tensor_type.shape.dim]
    inputs, outputs = model.graph.input, model.graph.output
    if len(inputs) != 1 or inputs[0].type.tensor_type.elem_type != onnx.TensorProto.FLOAT or shape(inputs[0]) != [1, 3, size, size] or len(outputs) != 1:
        raise ValueError('Export must have one static float32 image input and one detection output.')
    dimensions = shape(outputs[0])
    if outputs[0].type.tensor_type.elem_type != onnx.TensorProto.FLOAT or len(dimensions) != 3 or dimensions[0] != 1:
        raise ValueError('Export has an incompatible detection tensor.')
    if contract == 'yolov8':
        valid = dimensions[1] == 4 + classes and isinstance(dimensions[2], int) and 0 < dimensions[2] <= 100000
    elif contract == 'yolo-end2end':
        valid = dimensions[2] == 6 and isinstance(dimensions[1], int) and 0 < dimensions[1] <= 1000
    else:
        valid = False
    if not valid:
        raise ValueError(f'Export output {dimensions} does not match {contract}; no Apollo model was published.')
    return dimensions
