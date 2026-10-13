"""Single-file model integrity through real ONNX Runtime, without devices."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np
import onnx
from onnx import helper, numpy_helper, TensorProto
import onnxruntime as ort

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'python'))
from apollo_cv.model_crypto import load_model


class InferenceIntegrityTests(unittest.TestCase):
    def model(self):
        incoming=helper.make_tensor_value_info('x',TensorProto.FLOAT,[1])
        outgoing=helper.make_tensor_value_info('y',TensorProto.FLOAT,[1])
        weights=numpy_helper.from_array(np.array([2],np.float32),'weights')
        graph=helper.make_graph([helper.make_node('Add',['x','weights'],['y'])],
                                'integrity fixture',[incoming],[outgoing],[weights])
        return helper.make_model(graph,opset_imports=[helper.make_opsetid('',17)],ir_version=10)

    def load(self,root,weights):
        meta={'model':weights.name,'sha256':hashlib.sha256(weights.read_bytes()).hexdigest()}
        manifest=root/'model.json';manifest.write_text(json.dumps(meta),encoding='utf-8')
        return load_model(manifest,meta)

    def options(self):
        options=ort.SessionOptions();options.intra_op_num_threads=1
        options.inter_op_num_threads=1;options.log_severity_level=4
        return options

    def test_inference_uses_verified_bytes_even_if_path_is_changed(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);weights=root/'weights.onnx'
            onnx.save_model(self.model(),weights)
            snapshot=self.load(root,weights)
            weights.write_bytes(b'replaced before inference starts')
            session=ort.InferenceSession(snapshot,self.options(),providers=['CPUExecutionProvider'])
            np.testing.assert_array_equal(session.run(None,{'x':np.array([3],np.float32)})[0],[5])

    def test_unsigned_external_sidecar_cannot_be_loaded_through_verified_manifest(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);weights=root/'weights.onnx'
            onnx.save_model(self.model(),weights,save_as_external_data=True,
                            all_tensors_to_one_file=True,location='unsigned.bin',size_threshold=0)
            self.assertTrue((root/'unsigned.bin').is_file())
            # The pathname API can load this unhashed sidecar. Apollo's snapshot
            # API must fail because the manifest authenticates only the ONNX file.
            ort.InferenceSession(str(weights),self.options(),providers=['CPUExecutionProvider'])
            snapshot=self.load(root,weights)
            with self.assertRaises(Exception):
                ort.InferenceSession(snapshot,self.options(),providers=['CPUExecutionProvider'])


if __name__=='__main__':
    unittest.main()
