"""Encrypted model integrity, Windows decryption and cancellable key IPC tests."""
import base64
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import queue
import stat
import struct
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch
from types import SimpleNamespace

ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'python'))
from apollo_cv import model_crypto as crypto

def module(name,path):
    spec=importlib.util.spec_from_file_location(name,path);value=importlib.util.module_from_spec(spec);spec.loader.exec_module(value);return value

worker=module('model_worker_test',ROOT/'tools/cv/worker.py')
pack=module('model_packer_test',ROOT/'tools/protect-models.py')
try:
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
except ImportError:AESGCM=None

class ModelSnapshotTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform=='win32','Windows directory junction')
    def test_actual_junction_cannot_escape_manifest_directory(self):
        import _winapi
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);models=root/'models';outside=root/'outside'
            models.mkdir();outside.mkdir();(outside/'model.onnx').write_bytes(b'outside model')
            junction=models/'redirect';_winapi.CreateJunction(str(outside),str(junction))
            try:
                with self.assertRaisesRegex(ValueError,'Redirected'):
                    crypto._model_path(models,'redirect/model.onnx')
            finally:
                os.rmdir(junction) # Remove only the fixture junction, never its target.
            self.assertEqual((outside/'model.onnx').read_bytes(),b'outside model')

    def test_remote_device_and_traversal_paths_rejected_before_filesystem_lookup(self):
        for reference in [r'\\untrusted.example\share\model.onnx',r'\\?\C:\model.onnx',
                          r'C:\model.onnx','C:model.onnx','/model.onnx','../model.onnx',
                          r'sub\..\model.onnx','model.onnx:stream','file://host/model.onnx','NUL.onnx']:
            with self.subTest(reference=reference),patch.object(Path,'lstat',side_effect=AssertionError('Network lookup')):
                with self.assertRaisesRegex(ValueError,'local file'):
                    crypto._model_path(Path('fixture'),reference)

    def test_encrypted_alternative_rejects_reparse_point_before_read(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);manifest=root/'model.json';manifest.write_text('{}')
            encrypted=root/'model.ennx';original=Path.lstat
            def redirected(path,**kwargs):
                if path==encrypted:
                    return SimpleNamespace(st_mode=stat.S_IFREG,st_file_attributes=stat.FILE_ATTRIBUTE_REPARSE_POINT)
                return original(path,**kwargs)
            with patch.object(Path,'lstat',redirected),patch.object(Path,'open',side_effect=AssertionError('Redirected read')):
                with self.assertRaisesRegex(ValueError,'Redirected'):
                    crypto.load_model(manifest,{'model':'model.onnx','sha256':'0'*64})

    def test_plain_inference_receives_verified_snapshot_after_file_replacement(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);weights=root/'model.onnx';plain=b'verified model'
            weights.write_bytes(plain)
            manifest=root/'model.json';manifest.write_text('{}')
            meta={'model':weights.name,'sha256':hashlib.sha256(plain).hexdigest()}
            result=crypto.load_model(manifest,meta)
            weights.write_bytes(b'replacement after validation')
            self.assertIsInstance(result,bytes)
            self.assertEqual(result,plain)
            with self.assertRaisesRegex(ValueError,'checksum'):
                crypto.load_model(manifest,meta)

    def test_growing_file_is_bounded_even_when_earlier_stat_reported_small(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);weights=root/'model.onnx';plain=b'x'*128
            weights.write_bytes(plain);manifest=root/'model.json';manifest.write_text('{}')
            meta={'model':weights.name,'sha256':hashlib.sha256(plain).hexdigest()}
            original=Path.stat
            def small_stat(path,**kwargs):
                actual=original(path,**kwargs)
                if path==weights:
                    return SimpleNamespace(st_mode=actual.st_mode,st_size=1)
                return actual
            with patch.object(Path,'stat',small_stat):
                with self.assertRaisesRegex(ValueError,'too large'):
                    crypto.load_model(manifest,meta,maximum=16)

    def test_encrypted_and_manifest_reads_are_bounded_on_stream(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'growing-file';path.write_bytes(b'x'*65)
            with self.assertRaisesRegex(ValueError,'too large'):
                crypto._read_bounded(path,64)
            self.assertEqual(crypto._read_bounded(path,65),b'x'*65)

class ContainerTests(unittest.TestCase):
    def fixture(self,**changes):
        header=dict(version=1,keyId='1'*32,product='auto-swing',kind='onnx',sha256='2'*64,size=16);header.update(changes)
        raw=json.dumps(header).encode();return crypto.MAGIC+struct.pack('<I',len(raw))+raw+b'\0'*44

    def test_valid_header_and_exact_lengths(self):
        data=self.fixture();self.assertEqual(crypto.parse_container(data)[0]['product'],'auto-swing')
        for bad in (b'',data[:12],data[:-1],data+b'0',b'BADMAGIC'+data[8:],crypto.MAGIC+struct.pack('<I',100000)+data[12:]):
            with self.subTest(size=len(bad)),self.assertRaises(ValueError):crypto.parse_container(bad)

    def test_contract_and_duplicate_fields_rejected(self):
        for change in ({'version':True},{'version':2},{'size':True},{'size':0},{'product':'all-scripts'},{'kind':'python'},{'keyId':'../a'},{'sha256':'Z'*64},{'unknown':1}):
            with self.subTest(change=change),self.assertRaises(ValueError):crypto.parse_container(self.fixture(**change))
        raw=b'{"version":1,"version":1}';data=crypto.MAGIC+struct.pack('<I',len(raw))+raw+b'\0'*44
        with self.assertRaises(ValueError):crypto.parse_container(data)

    @unittest.skipUnless(sys.platform=='win32','Windows CNG')
    def test_nist_aes256_gcm_vector_and_tampering(self):
        cipher=bytes.fromhex('cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919')
        self.assertEqual(crypto.decrypt_aes_gcm(bytearray(32),bytes(12),cipher,b''),bytes(16))
        for key,nonce,c,aad in [(b'1'*32,bytes(12),cipher,b''),(bytes(32),b'1'*12,cipher,b''),(bytes(32),bytes(12),cipher[:-1]+bytes([cipher[-1]^1]),b''),(bytes(32),bytes(12),cipher,b'x')]:
            with self.assertRaises(ValueError):crypto.decrypt_aes_gcm(key,nonce,c,aad)

    @unittest.skipUnless(sys.platform=='win32' and AESGCM,'Owner packaging dependencies and Windows')
    def test_in_memory_roundtrip_preserves_manifest_and_fails_closed(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);plain=b'ONNX test payload'*100;original=root/'weights.onnx';original.write_bytes(plain)
            path=root/'model.json';meta={'model':'weights.onnx','sha256':hashlib.sha256(plain).hexdigest()}
            path.write_text(json.dumps(meta),encoding='utf-8');identity=hashlib.sha256(path.read_bytes()).hexdigest()
            container,header,key=pack.seal(plain,'onnx','auto-swing');encrypted=root/'weights.ennx';encrypted.write_bytes(container)
            captured=[]
            def provide(request):captured.append(request);return bytearray(key)
            try:
                crypto.set_key_provider(provide);self.assertEqual(crypto.load_model(path,meta),plain)
                self.assertEqual(captured[0]['manifestSha256'],identity);self.assertEqual(captured[0]['containerSha256'],hashlib.sha256(container).hexdigest())
                self.assertEqual(original.read_bytes(),plain)
                original.unlink();self.assertEqual(crypto.load_model(path,meta),plain)
                crypto.set_key_provider(None)
                with self.assertRaisesRegex(ValueError,'matching script license'):crypto.load_model(path,meta)
                crypto.set_key_provider(lambda request:bytes(32))
                with self.assertRaises(ValueError):crypto.load_model(path,meta)
                encrypted.write_bytes(container[:-1]+bytes([container[-1]^1]));crypto.set_key_provider(provide)
                with self.assertRaises(ValueError):crypto.load_model(path,meta)
                self.assertFalse(original.exists())
            finally:crypto.set_key_provider(None)

    @unittest.skipUnless(sys.platform=='win32','Windows DPAPI')
    def test_vault_roundtrip_and_corruption(self):
        data=b'private-test-key'*20;vault=pack.dpapi(data,True)
        self.assertNotIn(data,vault);self.assertEqual(pack.dpapi(vault,False),data)
        with self.assertRaises(RuntimeError):pack.dpapi(vault[:-1],False)

    @unittest.skipUnless(sys.platform=='win32' and AESGCM,'Owner packaging dependencies and Windows')
    def test_registration_export_wraps_key_and_exact_server_binding(self):
        from cryptography.hazmat.primitives import hashes,serialization
        from cryptography.hazmat.primitives.asymmetric import rsa,padding
        authority=rsa.generate_private_key(public_exponent=65537,key_size=2048)
        secret=bytes(range(32));record=dict(keyId='1'*32,product='auto-green',containerSha256='2'*64,manifestHashes=['3'*64],key=base64.b64encode(secret).decode())
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);vault=root/'vault.dpapi';public=root/'public.json';output=root/'registration.json'
            vault.write_bytes(pack.dpapi(json.dumps({'schema':1,'models':[record,dict(record,product='private')]}).encode(),True))
            public.write_text(json.dumps({'schema':1,'algorithm':'RSA-OAEP-256','spki':base64.b64encode(authority.public_key().public_bytes(serialization.Encoding.DER,serialization.PublicFormat.SubjectPublicKeyInfo)).decode()}))
            pack.export(vault,public,output);exported=json.loads(output.read_text());self.assertEqual(len(exported),1)
            self.assertNotIn(record['key'],output.read_text())
            opened=authority.decrypt(base64.b64decode(exported[0]['keyEnvelope']),padding.OAEP(mgf=padding.MGF1(hashes.SHA256()),algorithm=hashes.SHA256(),label=None))
            binding='\n'.join(['apollo-model-registration-v1',record['keyId'],record['product'],record['containerSha256'],','.join(record['manifestHashes'])])
            self.assertEqual(opened,secret+hashlib.sha256(binding.encode()).digest())

class ModelExchangeTests(unittest.TestCase):
    def test_success_and_late_reply_never_becomes_next_request(self):
        events=queue.Queue();stopped=threading.Event()
        class Writer:
            def send(self,event):events.put(event)
        exchange=worker.ModelKeyExchange(Writer(),stopped);results=queue.Queue()
        def ask():
            try:results.put(exchange.request({'keyId':'test'}))
            except RuntimeError as error:results.put(str(error))
        thread=threading.Thread(target=ask);thread.start();event=events.get(timeout=2)
        response=dict(version=1,command='model_key',requestId=event['requestId'],key=base64.b64encode(bytes(range(32))).decode(),error='')
        exchange.reply(response);thread.join(2);self.assertFalse(thread.is_alive());self.assertEqual(results.get_nowait(),bytes(range(32)))
        thread=threading.Thread(target=ask);thread.start();event2=events.get(timeout=2)
        exchange.reply(response);self.assertTrue(results.empty())
        exchange.reply(dict(response,requestId=event2['requestId'],key='',error='License revoked'))
        thread.join(2);self.assertEqual(results.get_nowait(),'License revoked')

    def test_stop_interrupts_pending_authorization(self):
        events=queue.Queue();stopped=threading.Event()
        class Writer:
            def send(self,event):events.put(event)
        exchange=worker.ModelKeyExchange(Writer(),stopped);errors=[]
        def ask():
            try:exchange.request({})
            except RuntimeError as error:errors.append(str(error))
        thread=threading.Thread(target=ask);thread.start();events.get(timeout=2);stopped.set();thread.join(2)
        self.assertFalse(thread.is_alive());self.assertEqual(errors,['Model loading stopped']);self.assertIsNone(exchange.pending)

    def test_malformed_key_response_rejected(self):
        exchange=worker.ModelKeyExchange(None,threading.Event())
        for key,error in [('not base64',''),('',''),(base64.b64encode(bytes(32)).decode(),'error')]:
            with self.assertRaises(ValueError):exchange.reply(dict(version=1,command='model_key',requestId=1,key=key,error=error))

if __name__=='__main__':unittest.main()
