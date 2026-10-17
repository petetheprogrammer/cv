"""Owner-only encrypted-copy verification, never connects to a console/server."""
import argparse
import base64
import hashlib
import importlib.util
import json
from pathlib import Path
import sys
import subprocess

ROOT=Path(__file__).resolve().parents[2]
def digest(data):return hashlib.sha256(data).hexdigest()

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('bundle','source','encrypted','vault'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--inference-model',type=Path,required=True);args=parser.parse_args()
    executable=args.bundle.resolve()/'python-runtime/apollo_python.exe'
    if Path(sys.executable).resolve()!=executable:
        raise SystemExit(subprocess.call([str(executable),'-I','-B',__file__,*sys.argv[1:]]))
    from apollo_cv import model_crypto
    assert model_crypto.__name__ in sys.builtin_module_names
    spec=importlib.util.spec_from_file_location('owner_model_pack',ROOT/'tools/protect-models.py')
    pack=importlib.util.module_from_spec(spec);spec.loader.exec_module(pack)
    records=json.loads(pack.dpapi(args.vault.read_bytes(),False))['models']
    keys={x['keyId']:x for x in records};checked=0
    for record in records:
        data=(args.encrypted/record['file']).read_bytes();assert digest(data)==record['containerSha256']
        header,aad,nonce,cipher=model_crypto.parse_container(data)
        key=bytearray(base64.b64decode(record['key']));plain=model_crypto.decrypt_aes_gcm(key,nonce,cipher,aad);key[:]=bytes(len(key))
        assert digest(plain)==record['sha256']==digest((args.source/record['source']).read_bytes())
        assert header['keyId']==record['keyId'] and header['product']==record['product'];checked+=1
    def provide(request):
        record=keys[request['keyId']]
        assert request['product']==record['product'] and request['containerSha256']==record['containerSha256'] and request['manifestSha256'] in record['manifestHashes']
        return bytearray(base64.b64decode(record['key']))
    original=args.source/args.inference_model;encrypted=args.encrypted/args.inference_model
    assert original.read_bytes()==encrypted.read_bytes() # Calibration identity.
    model_crypto.set_key_provider(provide)
    try:model=model_crypto.load_model(encrypted,json.loads(encrypted.read_text(encoding='utf-8-sig')))
    finally:model_crypto.set_key_provider(None)
    assert isinstance(model,bytes)
    import numpy as np
    import onnxruntime as ort
    options=ort.SessionOptions();options.intra_op_num_threads=2;options.inter_op_num_threads=1;options.log_severity_level=3
    original_weights=original.parent/json.loads(original.read_text(encoding='utf-8-sig'))['model']
    first=ort.InferenceSession(str(original_weights),sess_options=options,providers=['CPUExecutionProvider'])
    second=ort.InferenceSession(model,sess_options=options,providers=['CPUExecutionProvider'])
    input=first.get_inputs()[0];tensor=np.zeros(input.shape,np.float32)
    a=first.run(None,{input.name:tensor});b=second.run(None,{input.name:tensor})
    for x,y in zip(a,b):np.testing.assert_array_equal(x,y)
    print(json.dumps({'verifiedEncryptedCopies':checked,'originalHashesMatch':True,'compiledDecryption':True,'manifestIdentityPreserved':True,'inMemoryOnnxInferenceMatches':True,'provider':'CPU (no controller output)'}))

if __name__=='__main__':main()
