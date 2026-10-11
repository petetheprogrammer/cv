"""Prepare immutable Apollo ENNX copies and a private Windows DPAPI key vault."""
from __future__ import annotations
import argparse
import base64
import ctypes
from ctypes import wintypes as w
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import uuid

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'python'))
from apollo_cv.model_crypto import MAGIC, MAX_MODEL, parse_container

class Blob(ctypes.Structure):
    _fields_=[('size',w.DWORD),('data',ctypes.POINTER(ctypes.c_ubyte))]

def dpapi(data,protect):
    if sys.platform!='win32':raise RuntimeError('The owner key vault requires Windows DPAPI')
    api=ctypes.WinDLL('crypt32.dll');kernel=ctypes.WinDLL('kernel32.dll')
    kernel.LocalFree.argtypes=[ctypes.c_void_p];kernel.LocalFree.restype=ctypes.c_void_p
    buffer=ctypes.create_string_buffer(data);source=Blob(len(data),ctypes.cast(buffer,ctypes.POINTER(ctypes.c_ubyte)));dest=Blob()
    fn=api.CryptProtectData if protect else api.CryptUnprotectData
    fn.argtypes=[ctypes.POINTER(Blob),ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p,w.DWORD,ctypes.POINTER(Blob)]
    fn.restype=w.BOOL
    try:
        if not fn(ctypes.byref(source),None,None,None,None,1,ctypes.byref(dest)):raise RuntimeError('Windows could not protect/open the owner key vault')
        return ctypes.string_at(dest.data,dest.size)
    finally:
        ctypes.memset(buffer,0,len(buffer))
        if dest.data:ctypes.memset(dest.data,0,dest.size);kernel.LocalFree(dest.data)

def sha(data):return hashlib.sha256(data).hexdigest()

def product(meta):
    classes={x.strip().lower() for x in meta.get('classes',[]) if isinstance(x,str)}
    if classes and classes<= {'ball','baseball','pitch_marker'}:return 'auto-swing'
    if classes=={'meter'}:return 'auto-green'
    if classes & {'bobber','on_water','under_water'}:return 'private'
    if classes and classes <= {'ally','enemy','hero','mega','pack','enemy_nameplate'}:return 'aim-engine'
    return 'private' # Unknown/owner exports are archived, never assigned a paid license by guesswork.

def seal(data,kind,product_name,key_id=None,key=None):
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    if not 0<len(data)<=MAX_MODEL:raise ValueError('Model is empty or exceeds 512 MiB')
    key=key or os.urandom(32);key_id=key_id or uuid.uuid4().hex
    header={'version':1,'keyId':key_id,'product':product_name,'kind':kind,'sha256':sha(data),'size':len(data)}
    encoded=json.dumps(header,separators=(',',':'),sort_keys=True).encode('utf-8')
    aad=MAGIC+struct.pack('<I',len(encoded))+encoded;nonce=os.urandom(12)
    container=aad+nonce+AESGCM(key).encrypt(nonce,data,aad)
    parsed,auth,n,cipher=parse_container(container)
    if parsed!=header or AESGCM(key).decrypt(n,cipher,auth)!=data:raise RuntimeError('Encryption verification failed')
    return container,header,key

def files_under(root):
    for parent,dirs,files in os.walk(root,followlinks=False):
        for name in dirs+files:
            path=Path(parent)/name
            if path.is_symlink() or path.is_junction() or not path.resolve().is_relative_to(root):
                raise ValueError('Model source contains a link or path outside its root')
        for name in files:yield Path(parent)/name

def prepare(source,output,vault):
    source=source.resolve(strict=True);output=output.resolve();vault=vault.resolve()
    if output.exists() or vault.exists():raise ValueError('Use a new output folder and new owner vault file')
    if output.is_relative_to(source) or vault.is_relative_to(output) or vault.is_relative_to(source):
        raise ValueError('Keep the distribution and private vault separate from the source and each other')
    paths=list(files_under(source));manifests={};models={}
    for path in paths:
        if path.suffix.lower()!='.json' or path.stat().st_size>65536:continue
        try:meta=json.loads(path.read_text(encoding='utf-8-sig'))
        except (ValueError,UnicodeError):continue
        if not isinstance(meta,dict) or meta.get('schema')!='apollo.aim-model/1':continue
        relative=meta.get('model')
        if not isinstance(relative,str) or Path(relative).is_absolute():raise ValueError('Distribution manifests must use relative model paths')
        model=(path.parent/relative).resolve(strict=True)
        if not model.is_relative_to(source) or model.suffix.lower()!='.onnx':raise ValueError('Manifest model escapes the source or is not ONNX')
        if sha(model.read_bytes())!=meta.get('sha256'):raise ValueError('A source model does not match its manifest checksum')
        name=product(meta);entry=models.setdefault(model,{'product':name,'manifests':[]})
        if entry['product']!=name:raise ValueError('A shared model has conflicting script assignments')
        entry['manifests'].append(sha(path.read_bytes()));manifests[path]=name
    weights=[path for path in paths if path.suffix.lower() in ('.onnx','.pt')]
    if not weights:raise ValueError('No ONNX models or training checkpoints found')
    output.mkdir(parents=True);records=[];secrets=[]
    for path in sorted(weights):
        original=path.read_bytes();info=models.get(path,{'product':'private','manifests':[]})
        kind='onnx' if path.suffix.lower()=='.onnx' else 'checkpoint'
        container,header,key=seal(original,kind,info['product'])
        relative=path.relative_to(source)
        relative=relative.with_suffix('.ennx') if kind=='onnx' else Path(str(relative)+'.ennx')
        target=output/relative
        if target.exists():raise ValueError('Encrypted output filename collision')
        target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(container)
        if sha(target.read_bytes())!=sha(container) or sha(path.read_bytes())!=header['sha256']:raise RuntimeError('Written container or original changed during preparation')
        record={'keyId':header['keyId'],'product':header['product'],'kind':kind,'file':relative.as_posix(),
            'source':path.relative_to(source).as_posix(),'sha256':header['sha256'],'containerSha256':sha(container),'manifestHashes':sorted(set(info['manifests']))}
        records.append(record);secrets.append(dict(record,key=base64.b64encode(key).decode()))
    for path in manifests:
        target=output/path.relative_to(source);target.parent.mkdir(parents=True,exist_ok=True)
        target.write_bytes(path.read_bytes()) # Exact bytes preserve saved calibration identity.
    vault.parent.mkdir(parents=True,exist_ok=True)
    protected=dpapi(json.dumps({'schema':1,'models':secrets},separators=(',',':')).encode(),True)
    with vault.open('xb') as stream:stream.write(protected)
    # Prove the saved owner vault decrypts and every persisted container matches.
    restored=json.loads(dpapi(vault.read_bytes(),False))
    if restored['models']!=secrets:raise RuntimeError('Owner vault verification failed')
    (output/'encrypted-models.json').write_text(json.dumps({'schema':1,'models':records},indent=2)+'\n',encoding='utf-8')
    print(json.dumps({'encrypted':len(records),'onnx':sum(x['kind']=='onnx' for x in records),'checkpoints':sum(x['kind']=='checkpoint' for x in records),
        'licensedModels':sum(x['product']!='private' for x in records),'privateArchives':sum(x['product']=='private' for x in records),'originalsPreserved':True}))

def export(vault,public_key,output):
    from cryptography.hazmat.primitives import hashes,serialization
    from cryptography.hazmat.primitives.asymmetric import padding,rsa
    authority=json.loads(public_key.read_text(encoding='utf-8-sig'))
    if authority.get('schema')!=1 or authority.get('algorithm')!='RSA-OAEP-256':raise ValueError('Unsupported server import authority')
    key=serialization.load_der_public_key(base64.b64decode(authority['spki'],validate=True))
    if not isinstance(key,rsa.RSAPublicKey) or key.key_size<2048:raise ValueError('Expected the server RSA public import key')
    records=json.loads(dpapi(vault.read_bytes(),False))['models'];result=[]
    for record in records:
        if record['product']=='private':continue
        binding='\n'.join(['apollo-model-registration-v1',record['keyId'],record['product'],record['containerSha256'],','.join(record['manifestHashes'])])
        wrapped=key.encrypt(base64.b64decode(record['key'],validate=True)+hashlib.sha256(binding.encode()).digest(),padding.OAEP(mgf=padding.MGF1(hashes.SHA256()),algorithm=hashes.SHA256(),label=None))
        result.append({name:record[name] for name in ('keyId','product','containerSha256','manifestHashes')}|{'keyEnvelope':base64.b64encode(wrapped).decode()})
    with output.open('x',encoding='utf-8') as stream:json.dump(result,stream,indent=2);stream.write('\n')
    print('Encrypted model registrations: '+str(len(result)))

def main():
    parser=argparse.ArgumentParser(description=__doc__);commands=parser.add_subparsers(dest='command',required=True)
    create=commands.add_parser('prepare')
    for name in ('source','output','vault'):create.add_argument('--'+name,type=Path,required=True)
    registration=commands.add_parser('export-registration')
    for name in ('vault','public-key','output'):registration.add_argument('--'+name,type=Path,required=True)
    args=parser.parse_args()
    if args.command=='prepare':prepare(args.source,args.output,args.vault)
    else:export(args.vault,args.public_key,args.output)

if __name__=='__main__':main()
