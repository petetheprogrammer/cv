"""Exercise a real CUDA convolution. This is not an Overwatch/model benchmark."""
import argparse
import json
from pathlib import Path
import tempfile
import sys
import numpy as np
import onnx
from onnx import helper, TensorProto, numpy_helper
import onnxruntime as ort
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))
from apollo_cv.cuda import prepare_cuda

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    prepare_cuda()
    x = helper.make_tensor_value_info("x", TensorProto.FLOAT, [1, 3, 16, 16])
    y = helper.make_tensor_value_info("y", TensorProto.FLOAT, [1, 4, 14, 14])
    weights = numpy_helper.from_array(np.ones((4, 3, 3, 3), np.float32), "weights")
    graph = helper.make_graph([helper.make_node("Conv", ["x", "weights"], ["y"])], "apollo_gpu_check", [x], [y], [weights])
    model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 17)], ir_version=10)
    with tempfile.TemporaryDirectory(prefix="apollo-gpu-", ignore_cleanup_errors=True) as temp:
        options = ort.SessionOptions()
        options.enable_profiling = True
        options.profile_file_prefix = str(Path(temp) / "profile")
        session = ort.InferenceSession(model.SerializeToString(), options, providers=["CUDAExecutionProvider", "CPUExecutionProvider"])
        session.disable_fallback()
        result = session.run(None, {"x": np.ones((1, 3, 16, 16), np.float32)})[0]
        np.testing.assert_allclose(result, 27)
        profile = json.loads(Path(session.end_profiling()).read_text())
        nodes = [{"op": row.get("args", {}).get("op_name"), "provider": row.get("args", {}).get("provider")}
                 for row in profile if row.get("args", {}).get("op_name") == "Conv"]
        passed = any(node["provider"] == "CUDAExecutionProvider" for node in nodes)
        report = {"passed": passed, "onnxruntime": ort.__version__, "providers": session.get_providers(),
                  "convolution_nodes": nodes, "overwatch_model_tested": False, "capture_or_titan_opened": False}
        args.output.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(json.dumps(report, indent=2))
        if not passed:
            raise RuntimeError("CUDA execution was not verified")
        del session

if __name__ == "__main__":
    main()
