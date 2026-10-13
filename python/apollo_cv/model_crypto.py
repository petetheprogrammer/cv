"""Apollo ENNX v1: authenticated model containers, opened only in memory."""
import ctypes
from ctypes import wintypes as w
import hashlib
import json
from pathlib import Path, PureWindowsPath
import re
import stat
import struct

MAGIC = b'APENNX01'
MAX_HEADER = 4096
MAX_MODEL = 512*1024*1024
_provider = None

def set_key_provider(provider):
    global _provider
    _provider = provider

def _hash(value): return isinstance(value,str) and re.fullmatch('[a-f0-9]{64}',value) is not None

def _read_bounded(path, limit):
    # Enforce the bound on the opened stream, even if a file grows or is
    # replaced after a caller's stat(). Never hand ORT an unchecked second read.
    with path.open('rb') as stream:
        data=stream.read(limit+1)
    if len(data)>limit:raise ValueError('Model file is too large')
    return data

def _model_path(directory, reference):
    # Reject UNC/device/drive paths before any filesystem lookup: opening an
    # attacker-controlled SMB path can send Windows network credentials.
    if (not isinstance(reference,str) or not reference or len(reference)>4096
        or PureWindowsPath(reference).anchor or ':' in reference
        or any(ord(c)<32 for c in reference)):
        raise ValueError('Model must be a local file inside its manifest folder')
    parts=reference.replace('\\','/').split('/')
    if any(p in ('','.','..') or p.endswith((' ','.'))
           or re.match(r'(?i)^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)',p) for p in parts):
        raise ValueError('Model must be a local file inside its manifest folder')
    candidate=directory
    for part in parts:
        candidate=candidate/part
        try:info=candidate.lstat()
        except FileNotFoundError:continue
        if stat.S_ISLNK(info.st_mode) or getattr(info,'st_file_attributes',0)&getattr(stat,'FILE_ATTRIBUTE_REPARSE_POINT',0x400):
            raise ValueError('Redirected model paths are forbidden')
    return candidate

def parse_container(data):
    if not isinstance(data,bytes) or len(data)<40 or len(data)>MAX_MODEL+MAX_HEADER+40 or data[:8]!=MAGIC:
        raise ValueError('Invalid encrypted model container')
    size=struct.unpack_from('<I',data,8)[0]
    if not 1<=size<=MAX_HEADER or len(data)<12+size+28: raise ValueError('Invalid encrypted model header')
    def unique(pairs):
        result={}
        for key,value in pairs:
            if key in result: raise ValueError('Duplicate encrypted model field')
            result[key]=value
        return result
    header=json.loads(data[12:12+size].decode('utf-8'),object_pairs_hook=unique)
    if (not isinstance(header,dict) or set(header)!={'version','keyId','product','kind','sha256','size'}
        or type(header['version']) is not int or header['version']!=1 or not isinstance(header['keyId'],str)
        or re.fullmatch('[a-f0-9]{32}',header['keyId']) is None
        or header['product'] not in ('auto-swing','aim-engine','auto-green','private')
        or header['kind'] not in ('onnx','checkpoint') or not _hash(header['sha256'])
        or type(header['size']) is not int or not 0<header['size']<=MAX_MODEL
        or len(data)!=12+size+12+header['size']+16):
        raise ValueError('Unsupported encrypted model contract')
    return header,data[:12+size],data[12+size:24+size],data[24+size:]

class _Auth(ctypes.Structure):
    _fields_=[('cbSize',w.ULONG),('dwInfoVersion',w.ULONG),('pbNonce',ctypes.c_void_p),('cbNonce',w.ULONG),
        ('pbAuthData',ctypes.c_void_p),('cbAuthData',w.ULONG),('pbTag',ctypes.c_void_p),('cbTag',w.ULONG),
        ('pbMacContext',ctypes.c_void_p),('cbMacContext',w.ULONG),('cbAAD',w.ULONG),('cbData',ctypes.c_ulonglong),('dwFlags',w.ULONG)]

def decrypt_aes_gcm(key,nonce,ciphertext,aad):
    # Windows CNG performs AES-GCM/tag verification. No home-grown cipher,
    # global embedded model key, temporary ONNX file or plaintext fallback.
    if len(key)!=32 or len(nonce)!=12 or not 16<len(ciphertext)<=MAX_MODEL+16: raise ValueError('Invalid model encryption parameters')
    api=ctypes.WinDLL('bcrypt.dll')
    ptr=ctypes.c_void_p;ulong=w.ULONG
    signatures={
        'BCryptOpenAlgorithmProvider':[ctypes.POINTER(ptr),w.LPCWSTR,w.LPCWSTR,ulong],
        'BCryptSetProperty':[ptr,w.LPCWSTR,ptr,ulong,ulong],
        'BCryptGetProperty':[ptr,w.LPCWSTR,ptr,ulong,ctypes.POINTER(ulong),ulong],
        'BCryptGenerateSymmetricKey':[ptr,ctypes.POINTER(ptr),ptr,ulong,ptr,ulong,ulong],
        'BCryptDecrypt':[ptr,ptr,ulong,ptr,ptr,ulong,ptr,ulong,ctypes.POINTER(ulong),ulong],
        'BCryptDestroyKey':[ptr], 'BCryptCloseAlgorithmProvider':[ptr,ulong]}
    for name,types in signatures.items():getattr(api,name).argtypes=types;getattr(api,name).restype=w.LONG
    def ok(status):
        if status!=0:raise ValueError('Encrypted model authentication failed')
    algorithm=ptr();handle=ptr();secret=ctypes.create_string_buffer(bytes(key));output=ctypes.create_string_buffer(len(ciphertext)-16);objects=None
    try:
        ok(api.BCryptOpenAlgorithmProvider(ctypes.byref(algorithm),'AES',None,0))
        mode=ctypes.create_unicode_buffer('ChainingModeGCM');ok(api.BCryptSetProperty(algorithm,'ChainingMode',mode,ctypes.sizeof(mode),0))
        length=ulong();received=ulong();ok(api.BCryptGetProperty(algorithm,'ObjectLength',ctypes.byref(length),4,ctypes.byref(received),0))
        if not 0<length.value<=65536:raise ValueError('Unexpected model cipher storage')
        objects=ctypes.create_string_buffer(length.value)
        ok(api.BCryptGenerateSymmetricKey(algorithm,ctypes.byref(handle),objects,length.value,secret,32,0))
        n=ctypes.create_string_buffer(nonce);a=ctypes.create_string_buffer(aad);tag=ctypes.create_string_buffer(ciphertext[-16:]);cipher=ctypes.create_string_buffer(ciphertext[:-16])
        auth=_Auth();auth.cbSize=ctypes.sizeof(auth);auth.dwInfoVersion=1
        auth.pbNonce=ctypes.cast(n,ptr);auth.cbNonce=12;auth.pbAuthData=ctypes.cast(a,ptr);auth.cbAuthData=len(aad);auth.pbTag=ctypes.cast(tag,ptr);auth.cbTag=16
        ok(api.BCryptDecrypt(handle,cipher,len(ciphertext)-16,ctypes.byref(auth),None,0,output,len(output),ctypes.byref(received),0))
        if received.value!=len(output):raise ValueError('Invalid decrypted model size')
        return output.raw
    finally:
        ctypes.memset(secret,0,len(secret));ctypes.memset(output,0,len(output))
        if handle:api.BCryptDestroyKey(handle)
        if objects is not None:ctypes.memset(objects,0,len(objects))
        if algorithm:api.BCryptCloseAlgorithmProvider(algorithm,0)

def load_model(manifest_path,metadata,maximum=MAX_MODEL):
    path=Path(manifest_path).resolve(strict=True)
    original=_model_path(path.parent,metadata['model'])
    if original.suffix.lower() not in ('.onnx','.ennx'):raise ValueError('Expected an ONNX or encrypted ENNX model')
    encrypted=_model_path(path.parent,str(original.relative_to(path.parent).with_suffix('.ennx')))
    if encrypted.is_file():
        if encrypted.stat().st_size>maximum+MAX_HEADER+40:raise ValueError('Encrypted model is too large')
        data=_read_bounded(encrypted,maximum+MAX_HEADER+40);header,aad,nonce,cipher=parse_container(data)
        if header['kind']!='onnx' or header['product']=='private' or header['sha256']!=metadata.get('sha256') or header['size']>maximum:
            raise ValueError('Encrypted model does not match this script model manifest')
        if _provider is None:raise ValueError('Sign in to Apollo with the matching script license to load this model')
        request={'keyId':header['keyId'],'product':header['product'],'containerSha256':hashlib.sha256(data).hexdigest(),
                 'manifestSha256':hashlib.sha256(_read_bounded(path,65536)).hexdigest()}
        key=_provider(request)
        try:plain=decrypt_aes_gcm(key,nonce,cipher,aad)
        finally:
            if isinstance(key,bytearray):key[:]=b'\0'*len(key)
        if hashlib.sha256(plain).hexdigest()!=header['sha256']:raise ValueError('Decrypted model checksum mismatch')
        return plain
    if original.suffix.lower()!='.onnx' or not original.is_file() or original.stat().st_size>maximum:
        raise ValueError('Model file is missing or too large')
    plain=_read_bounded(original,maximum)
    if hashlib.sha256(plain).hexdigest()!=metadata.get('sha256'):raise ValueError('Model checksum does not match its manifest')
    # Inference receives the exact bytes whose hash was checked. A pathname
    # lets a later replacement bypass this check and permits external sidecars
    # outside the manifest's single-file integrity contract.
    return plain
