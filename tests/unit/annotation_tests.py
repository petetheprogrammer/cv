"""Dataset integrity, review gating, video resume and actual coordinate export."""
import hashlib
import json
import math
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/annotation'))
import cv2
import numpy as np
import project
import worker


class AnnotationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.base = Path(self.temp.name)
        self.root = self.base / 'project'
        self.data = project.create(self.root)

    def tearDown(self):
        self.temp.cleanup()

    def frame(self, ident='one', split='train', status='pending', boxes=None, color=20, match=None):
        video = dict(id=ident, match=match or ident, split=split, sha256=ident, path=ident+'.mp4')
        self.data['videos'].append(video)
        image = np.full((100, 200, 3), color, np.uint8)
        ok, encoded = cv2.imencode('.jpg', image)
        self.assertTrue(ok)
        frame = dict(id=ident, video_id=ident, width=200, height=100, source_frame=0, time_seconds=0,
                     image=f'frames/{ident}.jpg', annotation=f'annotations/{ident}.json', image_sha256=hashlib.sha256(encoded).hexdigest())
        (self.root / frame['image']).write_bytes(encoded.tobytes())
        project.atomic_json(self.root / frame['annotation'], dict(review=status, boxes=boxes or []))
        self.data['frames'].append(frame)
        project.atomic_json(self.root / 'project.json', self.data)
        return frame

    def test_export_only_approved_with_correct_normalization_and_negative(self):
        self.frame('train', status='approved', boxes=[[20,10,120,60]], color=20)
        self.frame('val', split='valid', status='approved', color=40)
        self.frame('skip', status='skipped', color=60)
        self.frame('pending', color=80)
        result = project.export(self.root, self.base / 'export')
        self.assertEqual(result['counts'], dict(train=1, valid=1, test=0))
        self.assertTrue(result['standalone_training_ready'])
        label = (self.base / 'export/train/labels/train.txt').read_text().split()
        self.assertEqual(list(map(float,label)), [0,.35,.35,.5,.5])
        self.assertEqual((self.base / 'export/valid/labels/val.txt').read_text(), '')
        # The actual training importer must accept a reviewed two-match export
        # without inventing an empty test split.
        import importlib.util
        spec = importlib.util.spec_from_file_location('annotation_training',Path(__file__).resolve().parents[2]/'tools/aim/train.py')
        training = importlib.util.module_from_spec(spec);spec.loader.exec_module(training)
        prepared=self.base/'training-inspection';prepared.mkdir()
        _, names, counts=training.prepare_dataset(self.base/'export/data.yaml',prepared,['enemy'])
        self.assertEqual(names,['enemy']);self.assertEqual(counts,dict(train=1,val=1))

    def test_review_edits_are_persisted_and_pending_excluded(self):
        f=self.frame()
        with self.assertRaisesRegex(ValueError,'Approve'):
            project.export(self.root,self.base/'empty')
        project.review(self.root,'one',[[0,0,20,40]],'approved')
        self.assertTrue(project.read_json(self.root/f['annotation'])['edited'])
        project.review(self.root,'one',[[1,1,20,40]],'pending')
        with self.assertRaisesRegex(ValueError,'Approve'):
            project.export(self.root,self.base/'still-empty')

    def test_boxes_reject_nan_reversed_outside_and_unknown_frame(self):
        self.frame()
        for box in ([0,0,math.nan,10],[20,0,2,10],[-1,0,10,10],[0,0,201,10]):
            with self.assertRaises(ValueError): project.review(self.root,'one',[box],'approved')
        with self.assertRaises(ValueError): project.review(self.root,'missing',[],'approved')

    def test_duplicate_pixels_cannot_cross_splits_or_disagree(self):
        self.frame('train',status='approved')
        self.frame('val',split='valid',status='approved')
        with self.assertRaisesRegex(ValueError,'Identical frames'):
            project.export(self.root,self.base/'export')
        self.assertFalse((self.base/'export').exists())

    def test_same_match_clips_share_split_and_assign_as_group(self):
        self.frame('a',match='Match 1')
        self.frame('b',match='match 1',color=40)
        project.assign_split(self.root,'MATCH 1','valid')
        self.assertEqual({v['split'] for v in project.load(self.root)['videos']},{'valid'})
        self.data['videos'][1]['split']='test'
        project.atomic_json(self.root/'project.json',self.data)
        with self.assertRaisesRegex(ValueError,'same split'):project.load(self.root)

    def test_train_only_never_invents_validation_and_preserves_existing_export(self):
        self.frame(status='approved')
        out=self.base/'export'
        result=project.export(self.root,out)
        self.assertFalse(result['standalone_training_ready'])
        with self.assertRaises(ValueError):project.export(self.root,out)
        self.assertTrue((out/'export-receipt.json').exists())

    def test_image_change_and_path_escape_rejected(self):
        f=self.frame(status='approved')
        (self.root/f['image']).write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError,'image changed'):project.export(self.root,self.base/'export')
        for key,value in [('image','../outside.jpg'),('id','../outside')]:
            original=f[key];f[key]=value
            self.data['frames'][0]=f;project.atomic_json(self.root/'project.json',self.data)
            with self.assertRaises(ValueError):project.load(self.root)
            f[key]=original

    def test_video_import_is_resumable_and_source_is_unchanged(self):
        path=self.base/'clip.avi'
        writer=cv2.VideoWriter(str(path),cv2.VideoWriter_fourcc(*'MJPG'),10,(200,100))
        self.assertTrue(writer.isOpened())
        for i in range(30): writer.write(np.full((100,200,3),i*5,np.uint8))
        writer.release();before=path.read_bytes()
        request=dict(videos=[str(path)],match='Practice 1',split='train',interval=.5)
        def stop(): return len(list((self.root/'annotations').glob('*.json')))>=2
        with self.assertRaises(InterruptedError):worker.import_videos(self.root,request,stop)
        result=worker.import_videos(self.root,request,lambda:False)
        self.assertEqual(result['frames'],6)
        self.assertEqual(worker.import_videos(self.root,request,lambda:False)['frames'],6)
        self.assertEqual(path.read_bytes(),before)
        self.assertEqual([f['source_frame'] for f in project.load(self.root)['frames']],[0,5,10,15,20,25])

    def sampling_clip(self, fps, count):
        path=self.base/'sampling.avi'
        writer=cv2.VideoWriter(str(path),cv2.VideoWriter_fourcc(*'MJPG'),fps,(64,48))
        self.assertTrue(writer.isOpened())
        for i in range(count):writer.write(np.full((48,64,3),i%200,np.uint8))
        writer.release()
        return dict(videos=[str(path)],match='Dense sampling',split='train',interval=.01)

    def test_ten_ms_samples_100_unique_frames_from_120_fps_video(self):
        request=self.sampling_clip(120,120)
        events=[]
        with patch.object(worker,'emit',side_effect=lambda **e:events.append(e)):
            result=worker.import_videos(self.root,request,lambda:False)
        frames=project.load(self.root)['frames']
        self.assertEqual(result['frames'],100)
        indices=[f['source_frame'] for f in frames]
        self.assertEqual(len(set(indices)),100)
        self.assertEqual(indices[:6],[0,1,2,4,5,6])
        self.assertEqual(indices[-1],119)
        self.assertAlmostEqual(frames[-1]['time_seconds'],119/120)
        self.assertEqual(events[-1]['done'],events[-1]['total'])

    def test_ten_ms_does_not_duplicate_60_fps_source_frames(self):
        request=self.sampling_clip(60,60)
        with patch.object(worker,'emit'):
            worker.import_videos(self.root,request,lambda:False)
        self.assertEqual([f['source_frame'] for f in project.load(self.root)['frames']],list(range(60)))

    def test_every_frame_resumes_at_source_fps_and_preserves_review(self):
        request=self.sampling_clip(120,120)
        request['every_frame']=True
        def stop():return len(list((self.root/'annotations').glob('*.json')))>=11
        with patch.object(worker,'emit'):
            with self.assertRaises(InterruptedError):worker.import_videos(self.root,request,stop)
            data=project.load(self.root)
            first=data['frames'][0]
            project.review(self.root,first['id'],[[2,3,20,25]],'approved')
            before=(self.root/first['annotation']).read_bytes()
            request['interval']=2 # Disabled interval field is irrelevant in this mode.
            result=worker.import_videos(self.root,request,lambda:False)
            self.assertEqual(result['frames'],120)
            self.assertEqual(worker.import_videos(self.root,request,lambda:False),result)
        data=project.load(self.root)
        self.assertEqual([f['source_frame'] for f in data['frames']],list(range(120)))
        self.assertAlmostEqual(data['videos'][0]['interval'],1/120)
        self.assertEqual((self.root/first['annotation']).read_bytes(),before)
        with patch.object(worker,'emit'),self.assertRaisesRegex(ValueError,'different match or sampling'):
            worker.import_videos(self.root,dict(request,every_frame=False),lambda:False)

    def test_sampling_rejects_invalid_intervals_without_changing_project(self):
        before=(self.root/'project.json').read_bytes()
        for interval in (0,-1,.009,60.01,float('nan'),float('inf')):
            with self.subTest(interval=interval),self.assertRaisesRegex(ValueError,'0.01 and 60'):
                worker.import_videos(self.root,dict(videos=['unused.mp4'],match='clip',interval=interval),lambda:False)
        self.assertEqual((self.root/'project.json').read_bytes(),before)

    def test_import_reports_checking_frame_counts_and_measured_eta(self):
        request=self.sampling_clip(120,120)
        request['every_frame']=True
        events=[]
        ticks=iter(range(10000))
        def record(**event):
            if event.get('phase')=='frames':
                self.assertEqual(event['done'],len(list((self.root/'annotations').glob('*.json'))))
            events.append(event)
        with patch.object(worker,'emit',side_effect=record),patch.object(worker.time,'monotonic',side_effect=lambda:next(ticks)/10):
            worker.import_videos(self.root,request,lambda:False)
        checking=[e for e in events if e.get('phase')=='checking']
        self.assertEqual(checking[0]['done'],0)
        self.assertEqual(checking[-1]['done'],checking[-1]['total'])
        self.assertEqual(checking[-1]['bytes_read'],Path(request['videos'][0]).stat().st_size)
        frames=[e for e in events if e.get('phase')=='frames']
        self.assertEqual(frames[0]['done'],0)
        self.assertIsNone(frames[0]['remaining_seconds'])
        self.assertEqual(frames[-1]['done'],120)
        self.assertEqual(frames[-1]['remaining_seconds'],0)
        estimates=[e for e in frames if e['remaining_seconds'] is not None and e['remaining_seconds']>0]
        self.assertTrue(estimates)
        self.assertGreater(estimates[0]['remaining_seconds'],estimates[-1]['remaining_seconds'])
        self.assertTrue(all(e['frames_per_second']>0 for e in estimates))
        self.assertTrue(all(e['video_index']==1 and e['video_count']==1 for e in events))

    def test_import_resume_and_multiple_videos_have_separate_progress(self):
        request=self.sampling_clip(120,30)
        request['every_frame']=True
        first=Path(request['videos'][0]);renamed=first.with_name('first.avi');first.rename(renamed)
        second=self.sampling_clip(60,20)['videos'][0]
        request['videos']=[str(renamed),second]
        with patch.object(worker,'emit'),self.assertRaises(InterruptedError):
            worker.import_videos(self.root,request,lambda:len(list((self.root/'annotations').glob('*.json')))>=5)
        events=[]
        with patch.object(worker,'emit',side_effect=lambda **e:events.append(e)):
            result=worker.import_videos(self.root,request,lambda:False)
        self.assertEqual(result['frames'],50)
        first=[e for e in events if e.get('phase')=='frames' and e['video_index']==1]
        second=[e for e in events if e.get('phase')=='frames' and e['video_index']==2]
        self.assertGreaterEqual(first[0]['done'],5)
        self.assertLess(first[0]['done'],30) # At most the small encode queue can finish on cancellation.
        self.assertEqual((first[-1]['done'],first[-1]['total']),(30,30))
        self.assertEqual((second[0]['done'],second[-1]['done'],second[-1]['total']),(0,20,20))
        self.assertTrue(all(e['video_count']==2 for e in events))

    def journal_fixture(self):
        frame=self.frame(status='approved',boxes=[[10,10,30,30]])
        self.data['frames']=[]
        project.atomic_json(self.root/'project.json',self.data)
        return frame

    def test_import_journal_recovers_after_interruption_and_keeps_review(self):
        frame=self.journal_fixture()
        before=(self.root/frame['annotation']).read_bytes()
        writer=project.ImportIndex(self.root,self.data)
        writer.append(frame)
        self.assertEqual(project.load(self.root)['frames'],[]) # No full rewrite for each frame.
        writer.stream.close() # Process interruption before checkpoint.
        with (self.root/'.import-frames.jsonl').open('ab') as stream:stream.write(b'{"partial":')
        recovered=project.load(self.root)
        writer=project.ImportIndex(self.root,recovered);writer.close()
        self.assertEqual(recovered['frames'],[frame])
        self.assertEqual(project.load(self.root)['frames'],[frame])
        self.assertEqual((self.root/frame['annotation']).read_bytes(),before)

    def test_import_journal_replay_after_snapshot_replace_is_idempotent(self):
        frame=self.journal_fixture()
        writer=project.ImportIndex(self.root,self.data);writer.append(frame)
        journal=(self.root/'.import-frames.jsonl').read_bytes()
        writer.close()
        (self.root/'.import-frames.jsonl').write_bytes(journal)
        recovered=project.load(self.root)
        writer=project.ImportIndex(self.root,recovered);writer.close()
        self.assertEqual(recovered['frames'],[frame])

    def test_failed_checkpoint_keeps_recoverable_journal(self):
        frame=self.journal_fixture()
        writer=project.ImportIndex(self.root,self.data);writer.append(frame)
        with patch.object(project,'atomic_json',side_effect=OSError('checkpoint fixture failure')):
            with self.assertRaises(OSError):writer.close()
        self.assertEqual(project.load(self.root)['frames'],[])
        recovered=project.load(self.root)
        writer=project.ImportIndex(self.root,recovered);writer.close()
        self.assertEqual(recovered['frames'],[frame])

    def test_invalid_journal_never_replaces_project(self):
        frame=self.journal_fixture()
        frame['image']='../escape.jpg'
        before=(self.root/'project.json').read_bytes()
        journal=(json.dumps(frame)+'\n').encode()
        (self.root/'.import-frames.jsonl').write_bytes(journal)
        with self.assertRaises(ValueError):project.ImportIndex(self.root,self.data)
        self.assertEqual((self.root/'project.json').read_bytes(),before)
        self.assertEqual((self.root/'.import-frames.jsonl').read_bytes(),journal)

    def test_import_checkpoints_large_batches_instead_of_each_frame(self):
        request=self.sampling_clip(120,600)
        request['every_frame']=True
        original=project.atomic_json
        writes=[]
        def saved(path,value):
            if Path(path).name=='project.json':writes.append(len(value['frames']))
            original(path,value)
        with patch.object(worker,'emit'),patch.object(project,'atomic_json',side_effect=saved):
            result=worker.import_videos(self.root,request,lambda:False)
        self.assertEqual(result['frames'],600)
        self.assertIn(512,writes)
        self.assertLess(len(writes),10)
        self.assertEqual(len(project.load(self.root)['frames']),600)

    def test_parallel_encoder_failure_resumes_without_reordering_frames(self):
        request=self.sampling_clip(120,30);request['every_frame']=True
        encode=cv2.imencode
        calls=0
        lock=threading.Lock()
        def fail_one(*args,**kwargs):
            nonlocal calls
            with lock:
                calls+=1;fail=calls==4
            return (False,None) if fail else encode(*args,**kwargs)
        with patch.object(worker,'emit'),patch.object(cv2,'imencode',side_effect=fail_one):
            with self.assertRaisesRegex(ValueError,'encoding failed'):
                worker.import_videos(self.root,request,lambda:False)
        saved=project.load(self.root)
        self.assertFalse(saved['videos'][0]['complete'])
        self.assertEqual([f['source_frame'] for f in saved['frames']],list(range(len(saved['frames']))))
        with patch.object(worker,'emit'):
            worker.import_videos(self.root,request,lambda:False)
        self.assertEqual([f['source_frame'] for f in project.load(self.root)['frames']],list(range(30)))

    def test_orphaned_frame_files_keep_approved_annotations_on_resume(self):
        request=self.sampling_clip(120,12);request['every_frame']=True
        with patch.object(worker,'emit'):worker.import_videos(self.root,request,lambda:False)
        data=project.load(self.root)
        last=data['frames'].pop()
        project.review(self.root,last['id'],[[2,3,20,25]],'approved')
        before=(self.root/last['annotation']).read_bytes()
        data['videos'][0]['complete']=False
        project.atomic_json(self.root/'project.json',data)
        with patch.object(worker,'emit'):worker.import_videos(self.root,request,lambda:False)
        self.assertEqual((self.root/last['annotation']).read_bytes(),before)
        self.assertEqual([f['source_frame'] for f in project.load(self.root)['frames']],list(range(12)))

    def test_sam_rerun_preserves_approved_and_backs_up_skipped(self):
        skipped=self.frame('skipped',status='skipped')
        approved=self.frame('approved',status='approved',boxes=[[10,10,30,30]],color=40)
        before=(self.root/approved['annotation']).read_bytes()
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,*args):return [[20.,10.,50.,60.]],[.8]
        request=dict(prompt='red player',model='test-fixture',threshold=.35,include_skipped=True)
        events=[]
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit',side_effect=lambda **e:events.append(e)):
            result=worker.annotate(self.root,request,lambda:False)
            self.assertEqual(result['annotated'],1)
            rerun=worker.annotate(self.root,request,lambda:False)
            self.assertEqual(rerun['annotated'],0)
        self.assertEqual((self.root/approved['annotation']).read_bytes(),before)
        item=project.read_json(self.root/skipped['annotation'])
        self.assertEqual(item['review'],'pending');self.assertEqual(len(item['boxes']),1)
        saved=project.read_json(self.root/'runs'/item['run_id']/'before/skipped.json')
        self.assertEqual(saved['review'],'skipped')
        self.assertEqual(project.read_json(self.root/'last-sam-run.json')['state'],'complete')
        self.assertTrue(any('remaining_seconds' in e for e in events))

    def test_sam_candidates_protect_manual_edits_and_skip_by_default(self):
        self.frame('unprocessed')
        f=self.frame('manual',boxes=[[2,3,4,5]],color=40)
        item=project.read_json(self.root/f['annotation']);item['edited']=True;project.atomic_json(self.root/f['annotation'],item)
        self.frame('skipped',status='skipped',color=60)
        self.frame('approved',status='approved',color=80)
        ids=lambda include:[f['id'] for f in worker.annotation_candidates(self.root,project.load(self.root),'new-signature',include)]
        self.assertEqual(ids(False),['unprocessed'])
        self.assertEqual(ids(True),['unprocessed','skipped'])

    def test_highest_confidence_selection_keeps_matching_box_and_score(self):
        boxes = [[1,2,3,4], [10,20,30,40], [50,60,70,80]]
        self.assertEqual(worker.highest_confidence_box(boxes,[.5,.9,.7]),([boxes[1]],[.9]))
        self.assertEqual(worker.highest_confidence_box(boxes,[.9,.9,.5]),([boxes[0]],[.9]))
        self.assertEqual(worker.highest_confidence_box([],[]),([],[]))
        for scores in ([.5], [.5,float('nan'),.7], [.5,1.1,.7]):
            with self.subTest(scores=scores),self.assertRaises(ValueError):
                worker.highest_confidence_box(boxes,scores)

    def test_highest_confidence_run_filters_ignore_area_before_selection(self):
        pending=self.frame('pending',color=80)
        empty=self.frame('empty',color=20)
        approved=self.frame('approved',status='approved',boxes=[[10,10,30,30]],color=40)
        edited=self.frame('edited',color=60)
        project.review(self.root,'edited',[[10,10,30,30]],'pending')
        protected={f['id']:(self.root/f['annotation']).read_bytes() for f in (approved,edited)}
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,image,*args):
                if image.getpixel((0,0))[0]==20:return [],[]
                return [[10.,40.,30.,60.],[140.,1.,190.,20.],[40.,40.,60.,60.]],[.7,.99,.9]
        request=dict(prompt='baseball',model='test-fixture',threshold=.35,speed=100,ignore_top_right=True)
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit'):
            worker.annotate(self.root,request,lambda:False)
            original=project.read_json(self.root/pending['annotation'])
            self.assertEqual(len(original['boxes']),2,'Default keeps multiple candidates')
            request['highest_confidence_only']=True
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],2)
            item=project.read_json(self.root/pending['annotation'])
            self.assertEqual(item['boxes'],[[40.,40.,60.,60.]])
            self.assertEqual(item['scores'],[.9])
            self.assertEqual(item['ignored_boxes'],1)
            self.assertEqual(item['limited_boxes'],1)
            self.assertNotEqual(item['signature'],original['signature'])
            self.assertEqual(project.read_json(self.root/empty['annotation'])['boxes'],[])
            receipt=project.read_json(self.root/'last-sam-run.json')
            self.assertTrue(receipt['highest_confidence_only'])
            self.assertEqual((receipt['boxes'],receipt['limited_boxes'],receipt['ignored_boxes']),(1,1,1))
            self.assertEqual(project.read_json(self.root/'runs'/item['run_id']/'before/pending.json'),original)
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0)
            request['highest_confidence_only']=False
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],2)
            self.assertEqual(len(project.read_json(self.root/pending['annotation'])['boxes']),2)
        for f in (approved,edited):self.assertEqual((self.root/f['annotation']).read_bytes(),protected[f['id']])

    def test_highest_confidence_option_rejects_non_boolean_before_model_load(self):
        self.frame('pending')
        with patch('sam3_backend.Sam3Annotator') as model,patch.object(worker,'emit'):
            for value in (1,'true',None):
                with self.subTest(value=value),self.assertRaises(ValueError):
                    worker.annotate(self.root,dict(prompt='baseball',model='fixture',highest_confidence_only=value),lambda:False)
            model.assert_not_called()

    def test_detection_window_crop_restore_filter_and_rerun(self):
        frame=self.frame('pending',color=80)
        approved=self.frame('approved',status='approved',boxes=[[10,10,30,30]])
        edited=self.frame('edited')
        project.review(self.root,'edited',[[10,10,30,30]],'pending')
        protected={f['id']:(self.root/f['annotation']).read_bytes() for f in (approved,edited)}
        source=(self.root/frame['image']).read_bytes()
        prepared=[]
        class CropSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def prepare(self,image):
                prepared.append(image.copy())
                return image
            def predict_prepared(self,image,*args):
                return [[81.,12.,95.,25.],[5.,5.,15.,15.],[20.,30.,40.,50.]],[.99,.7,.9]
        request=dict(prompt='baseball',model='fixture',speed=100,detection_region=[.2,.2,.8,.9],
                     ignore_top_right=True,ignore_region=[.6,.3,.7,.5],highest_confidence_only=True)
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',CropSam),patch.object(worker,'emit'):
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],1)
            self.assertEqual(prepared[0].size,(120,70),'SAM receives an actual crop, not a full-size mask')
            self.assertEqual(prepared[0].getpixel((85,15)),(0,0,0),'Ignore area is masked in original coordinates before cropping')
            self.assertEqual(prepared[0].getpixel((5,5)),(80,80,80))
            item=project.read_json(self.root/frame['annotation'])
            self.assertEqual(item['boxes'],[[60.,50.,80.,70.]])
            self.assertEqual(item['scores'],[.9])
            self.assertEqual((item['ignored_boxes'],item['limited_boxes']),(1,1))
            self.assertEqual(item['detection_region'],request['detection_region'])
            self.assertEqual(project.read_json(self.root/'last-sam-run.json')['detection_region'],request['detection_region'])
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0)
            request['detection_region']=[.1,.1,.8,.9]
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],1)
            self.assertNotEqual(project.read_json(self.root/frame['annotation'])['signature'],item['signature'])
            request['detection_region']=None
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],1)
            self.assertEqual(prepared[-1].size,(200,100))
            del request['detection_region']
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0,'Disabled window preserves legacy full-frame signatures')
        self.assertEqual((self.root/frame['image']).read_bytes(),source)
        for f in (approved,edited):self.assertEqual((self.root/f['annotation']).read_bytes(),protected[f['id']])

    def test_detection_window_bounds_and_invalid_request(self):
        self.assertEqual(worker.detection_rectangle(1920,1080,[.25,.25,.75,.75]),(480,270,1440,810))
        self.assertEqual(worker.detection_rectangle(1280,720,[.25,.25,.75,.75]),(320,180,960,540))
        self.assertEqual(worker.detection_rectangle(201,101,[.1,.1,.9,.9]),(20,10,181,91))
        self.assertEqual(worker.restore_detection_boxes([[0,0,161,81]],(20,10,181,91)),[[20,10,181,91]])
        with self.assertRaises(ValueError):worker.restore_detection_boxes([[0,0,162,81]],(20,10,181,91))
        with self.assertRaises(ValueError):worker.detection_rectangle(200,100,[0,0,.001,.001])
        self.frame()
        with patch('sam3_backend.Sam3Annotator') as model,patch.object(worker,'emit'):
            for region in (False,[],[0,0,0,1],[-.1,0,1,1],[0,0,1,2],[0,0,float('nan'),1],[0,0,True,1]):
                with self.subTest(region=region),self.assertRaises(ValueError):
                    worker.annotate(self.root,dict(prompt='baseball',model='fixture',detection_region=region),lambda:False)
            model.assert_not_called()

    def test_sam_prefetch_is_cpu_only_and_keeps_frame_order(self):
        for ident,color in [('first',20),('second',40),('third',60)]:self.frame(ident,color=color)
        owner=threading.get_ident();second_ready=threading.Event();seen=[];threads=[]
        class PreparedSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def prepare(self,image):
                threads.append(threading.get_ident())
                value=image.getpixel((0,0))[0]
                if value==40:second_ready.set()
                return value
            def predict_prepared(self,value,*args):
                self_test.assertEqual(threading.get_ident(),owner)
                if value==20:self_test.assertTrue(second_ready.wait(2),'Next CPU image is prepared during current prediction')
                seen.append(value);return [],[]
        self_test=self
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',PreparedSam),patch.object(worker,'emit'):
            worker.annotate(self.root,dict(prompt='baseball',model='fixture',speed=100),lambda:False)
        self.assertEqual(seen,[20,40,60])
        self.assertTrue(all(t!=owner for t in threads))

    def test_sam_cancel_backs_up_only_replaced_frames_and_preserves_the_rest(self):
        first=self.frame('first')
        second=self.frame('second',color=40)
        before=(self.root/second['annotation']).read_bytes()
        root=self.root
        self_test=self
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,*args):
                self_test.assertEqual(list((root/'runs').glob('*/before/*.json')),[])
                return [[1.,2.,10.,20.]],[.8]
        def cancelled():return 'generated_at' in project.read_json(self.root/first['annotation'])
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit'):
            with self.assertRaises(InterruptedError):worker.annotate(self.root,dict(prompt='baseball',model='fixture',speed=100),cancelled)
        receipt=project.read_json(self.root/'last-sam-run.json')
        self.assertEqual(receipt['done'],1);self.assertEqual(receipt['state'],'cancelled')
        backups=list((self.root/'runs'/receipt['run_id']/'before').glob('*.json'))
        self.assertEqual([p.name for p in backups],['first.json'])
        self.assertEqual((self.root/second['annotation']).read_bytes(),before)

    def test_sam_existing_label_scan_can_cancel_before_model_load(self):
        self.frame('first')
        before=(self.root/'annotations/first.json').read_bytes()
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator') as model,patch.object(worker,'emit'):
            with self.assertRaisesRegex(InterruptedError,'checking existing labels'):
                worker.annotate(self.root,dict(prompt='baseball',model='fixture',speed=100),lambda:True)
        model.assert_not_called()
        self.assertEqual((self.root/'annotations/first.json').read_bytes(),before)

    def sam_sequence(self, count, boundary=None):
        seed=self.frame('sequence')
        if boundary is not None:
            self.data['videos'].append(dict(self.data['videos'][0],id='second_video'))
        frames=[]
        for i in range(count):
            ident=f'seq_{i:04d}'
            frame=dict(seed,id=ident,source_frame=i,time_seconds=i/60,annotation=f'annotations/{ident}.json')
            if boundary is not None and i>=boundary:frame['video_id']='second_video'
            project.atomic_json(self.root/frame['annotation'],dict(review='pending',boxes=[],edited=False))
            frames.append(frame)
        self.data['frames']=frames
        project.atomic_json(self.root/'project.json',self.data)
        return frames

    def test_downtime_exact_30_10_300_repeats_and_can_recover_skips(self):
        frames=self.sam_sequence(682)
        calls=[]
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,*args):
                has_boxes=len(calls)%40<30;calls.append(has_boxes)
                # Several boxes in a frame still count as one detected frame.
                return ([[2.,3.,10.,20.]]*3,[.8]*3) if has_boxes else ([],[])
        request=dict(prompt='baseball',model='fixture',speed=100,downtime=dict(enabled=True))
        events=[]
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit',side_effect=lambda **e:events.append(e)):
            result=worker.annotate(self.root,request,lambda:False)
            self.assertEqual((result['annotated'],result['auto_skipped'],len(calls)),(82,600,82))
            for i,frame in enumerate(frames):
                item=project.read_json(self.root/frame['annotation'])
                skipped=40<=i<340 or 380<=i<680
                self.assertEqual(item['review'],'skipped' if skipped else 'pending')
                self.assertEqual('generated_at' in item,not skipped)
                if skipped:self.assertEqual(item['auto_skip']['reason'],'pitch_downtime')
            receipt=project.read_json(self.root/'last-sam-run.json')
            self.assertEqual((receipt['done'],receipt['inferred'],receipt['auto_skipped']),(682,82,600))
            self.assertTrue(any(e['state']=='skipping' and e['auto_skipped'] for e in events))
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0)
            signature=project.read_json(self.root/frames[0]['annotation'])['signature']
            changed=worker.downtime_options(dict(enabled=True,skip_frames=299))
            self.assertEqual(len(worker.annotation_candidates(self.root,project.load(self.root),signature,downtime=changed)),600,'Rule changes reconsider automatic exclusions without redoing matching predictions')
            self.assertEqual(len(worker.annotation_candidates(self.root,project.load(self.root),'changed-confidence',downtime=request['downtime'])),682,'Prediction changes reconsider automatic exclusions too')
            # A manual decision remains protected when automatic skips are retried.
            project.review(self.root,frames[40]['id'],[],'skipped')
            protected=(self.root/frames[40]['annotation']).read_bytes()
            request['downtime']['enabled']=False
            result=worker.annotate(self.root,request,lambda:False)
            self.assertEqual((result['annotated'],result['auto_skipped']),(599,0))
            self.assertEqual((self.root/frames[40]['annotation']).read_bytes(),protected)
            self.assertNotIn('auto_skip',project.read_json(self.root/frames[41]['annotation']))

    def test_downtime_requires_consecutive_detections_and_empty_frames(self):
        options=worker.downtime_options(dict(enabled=True,detected_frames=3,empty_frames=2,skip_frames=4))
        pattern=worker.DowntimePattern(options)
        # The initial broken streak does not arm. After arming, isolated misses
        # do not trigger until two consecutive empty frames arrive.
        values=[True,True,False,True,True,True,False,True,False,False]
        self.assertEqual([i for i,v in enumerate(values) if pattern.observe(i,'v',v)],[9])
        self.assertFalse(pattern.observe(10,'v',False))
        for i in range(11,14):self.assertFalse(pattern.observe(i,'v',True))
        self.assertFalse(pattern.observe(14,'other',False),'A new clip resets the streak')
        self.assertFalse(pattern.observe(15,'other',False))
        for i in range(16,19):pattern.observe(i,'other',True)
        self.assertFalse(pattern.observe(20,'other',False),'A gap in queued frames resets the streak')
        self.assertFalse(pattern.observe(21,'other',False))

    def test_downtime_stops_at_video_boundary_and_preserves_reviewed_frames(self):
        frames=self.sam_sequence(10,boundary=6)
        project.review(self.root,frames[4]['id'],[[1,2,10,20]],'approved')
        protected=(self.root/frames[4]['annotation']).read_bytes()
        calls=[]
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,*args):
                calls.append(1)
                return ([[1,2,10,20]],[.8]) if len(calls)<=2 else ([],[])
        request=dict(prompt='baseball',model='fixture',speed=100,downtime=dict(enabled=True,detected_frames=2,empty_frames=1,skip_frames=300))
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit'):
            result=worker.annotate(self.root,request,lambda:False)
        self.assertEqual((result['annotated'],result['auto_skipped']),(7,2))
        self.assertEqual((self.root/frames[4]['annotation']).read_bytes(),protected)
        self.assertEqual([i for i,f in enumerate(frames) if 'auto_skip' in project.read_json(self.root/f['annotation'])],[3,5])
        self.assertIn('generated_at',project.read_json(self.root/frames[6]['annotation']))

    def test_downtime_cancel_and_explicit_retry_do_not_lose_annotations(self):
        frames=self.sam_sequence(9)
        calls=[]
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,*args):
                calls.append(1)
                return ([[1,2,10,20]],[.8]) if len(calls)%3!=0 else ([],[])
        request=dict(prompt='baseball',model='fixture',speed=100,downtime=dict(enabled=True,detected_frames=2,empty_frames=1,skip_frames=4))
        untouched=(self.root/frames[4]['annotation']).read_bytes()
        cancelled=lambda:'auto_skip' in project.read_json(self.root/frames[3]['annotation'])
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit'):
            with self.assertRaises(InterruptedError):worker.annotate(self.root,request,cancelled)
            receipt=project.read_json(self.root/'last-sam-run.json')
            self.assertEqual((receipt['state'],receipt['done'],receipt['auto_skipped']),('cancelled',4,1))
            self.assertEqual((self.root/frames[4]['annotation']).read_bytes(),untouched)
            request['include_skipped']=True
            result=worker.annotate(self.root,request,lambda:False)
            self.assertEqual((result['annotated'],result['auto_skipped']),(6,0))
        self.assertTrue(all('generated_at' in project.read_json(self.root/f['annotation']) for f in frames))

    def test_downtime_settings_validation(self):
        self.assertEqual(worker.downtime_options(),dict(enabled=False,detected_frames=30,empty_frames=10,skip_frames=300))
        for value in (True,[],dict(enabled=1),dict(skip_frames=0),dict(empty_frames=1.5),dict(detected_frames=True),dict(skip_frames=10001)):
            with self.assertRaises(ValueError):worker.downtime_options(value)

    def test_ignore_area_masks_pixels_without_changing_source_or_coordinates(self):
        from PIL import Image
        image=Image.new('RGB',(200,100),(25,50,75))
        before=image.tobytes()
        masked=worker.mask_ignored_area(image,True)
        self.assertEqual(masked.size,image.size)
        self.assertEqual(worker.ignored_rectangle(200,100),(133,0,200,34))
        self.assertEqual(masked.getpixel((133,33)),(0,0,0))
        self.assertEqual(masked.getpixel((132,33)),(25,50,75))
        self.assertEqual(masked.getpixel((199,34)),(25,50,75))
        self.assertEqual(image.tobytes(),before)
        boxes=[[140,3,190,25],[120,5,150,40],[30,35,60,90],[120,0,133,34],[140,34,180,60]]
        scores=[.9,.8,.7,.6,.5]
        self.assertEqual(worker.remove_ignored_boxes(boxes,scores,200,100,True),(boxes[2:],scores[2:]))
        self.assertEqual(worker.remove_ignored_boxes(boxes,scores,200,100,False),(boxes,scores))

    def test_speed_pacing_changes_live_and_fastest_never_adds_sleep(self):
        clock=[0.]
        sleeps=[]
        def sleep(seconds):sleeps.append(seconds);clock[0]+=seconds
        with patch.object(worker.time,'monotonic',side_effect=lambda:clock[0]),patch.object(worker.time,'sleep',side_effect=sleep):
            worker.pace_frame(0.,100,lambda:False)
            self.assertEqual(sleeps,[])
            worker.pace_frame(0.,50,lambda:False)
            self.assertAlmostEqual(clock[0],.75)
            clock[0]=0.;sleeps.clear()
            speed=worker.pace_frame(0.,0,lambda:False,lambda:100 if clock[0]>=.1 else 0)
            self.assertEqual(speed,100);self.assertAlmostEqual(clock[0],.1)
            clock[0]=0.;sleeps.clear()
            worker.pace_frame(0.,0,lambda:clock[0]>=.1)
            self.assertAlmostEqual(clock[0],.1)
        for value in (-1,101,True,'100',math.nan,math.inf):
            with self.assertRaises(ValueError):worker.speed_value(value)

    def test_custom_ignore_region_uses_normalized_bounds_and_preserves_pixels(self):
        from PIL import Image
        region=[.1,.2,.4,.7]
        self.assertEqual(worker.ignored_rectangle(200,100,region),(20,20,80,70))
        self.assertEqual(worker.ignored_rectangle(400,300,region),(40,60,160,210))
        image=Image.new('RGB',(200,100),(25,50,75));before=image.tobytes()
        masked=worker.mask_ignored_area(image,True,region)
        self.assertEqual(masked.getpixel((20,20)),(0,0,0));self.assertEqual(masked.getpixel((79,69)),(0,0,0))
        self.assertEqual(masked.getpixel((80,69)),(25,50,75));self.assertEqual(masked.getpixel((19,20)),(25,50,75))
        self.assertEqual(masked.getpixel((150,10)),(25,50,75));self.assertEqual(image.tobytes(),before)
        boxes=[[10,30,30,50],[20,20,80,70],[80,20,90,70],[150,10,190,30]]
        self.assertEqual(worker.remove_ignored_boxes(boxes,[.9,.8,.7,.6],200,100,True,region),(boxes[2:],[.7,.6]))
        for invalid in ([],[0,0,0,1],[-.1,0,.5,.5],[0,0,1.1,1],[0,.5,1,.1],[True,0,1,1],[0,0,math.nan,1],[0,0,math.inf,1],'top-right'):
            with self.assertRaises(ValueError):worker.checked_ignore_region(invalid)
        self.assertEqual(worker.checked_ignore_region([2/3,0,1,1/3]),worker.DEFAULT_IGNORE_REGION)

    def test_mask_change_reruns_untouched_labels_but_speed_does_not(self):
        frame=self.frame('pending')
        manual=self.frame('manual',color=40)
        project.review(self.root,'manual',[[140,1,190,20]],'approved')
        protected=(self.root/manual['annotation']).read_bytes()
        original_image=(self.root/frame['image']).read_bytes()
        seen=[]
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,image,*args):
                seen.append(image.getpixel((150,10)))
                return [[140.,1.,190.,20.],[10.,40.,50.,80.]],[.9,.8]
        request=dict(prompt='pink healthbars',model='test-fixture',threshold=.35,speed=100)
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit'):
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],1)
            request['speed']=50
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0)
            request.update(ignore_top_right=True,speed=100)
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],1)
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0)
        item=project.read_json(self.root/frame['annotation'])
        self.assertEqual(item['boxes'],[[10.,40.,50.,80.]])
        self.assertEqual(item['scores'],[.8]);self.assertTrue(item['ignore_top_right'])
        self.assertEqual(item['ignored_boxes'],1)
        self.assertNotEqual(seen[0],(0,0,0));self.assertEqual(seen[1],(0,0,0))
        backup=project.read_json(self.root/'runs'/item['run_id']/'before/pending.json')
        self.assertEqual(len(backup['boxes']),2)
        self.assertEqual((self.root/manual['annotation']).read_bytes(),protected)
        self.assertEqual((self.root/frame['image']).read_bytes(),original_image)
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit'):
            request['ignore_region']=list(worker.DEFAULT_IGNORE_REGION)
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0,'Explicit default preserves the previous fixed-region signature')
            request['ignore_region']=[0,.3,.3,1]
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],1,'Changing the rectangle regenerates untouched pending suggestions')
            changed=project.read_json(self.root/frame['annotation'])
            self.assertEqual(changed['boxes'],[[140.,1.,190.,20.]])
            self.assertEqual(changed['ignore_region'],[0,.3,.3,1])
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0)
            request['ignore_top_right']=False
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],1)
            request['ignore_region']=[.1,.1,.5,.5]
            self.assertEqual(worker.annotate(self.root,request,lambda:False)['annotated'],0,'Disabled masks do not invalidate predictions when their geometry changes')
        self.assertEqual((self.root/manual['annotation']).read_bytes(),protected)

    def test_live_speed_is_recorded_without_changing_prediction_request(self):
        self.frame('pending')
        class StubSam:
            identity={'test_fixture':True}
            def __init__(self,*args):pass
            def predict(self,*args):return [],[]
        request=dict(prompt='pink healthbars',model='test-fixture',threshold=.35,speed=0)
        events=[]
        with patch('sam3_backend.model_identity',return_value={'test_fixture':True}),patch('sam3_backend.Sam3Annotator',StubSam),patch.object(worker,'emit',side_effect=lambda **e:events.append(e)),patch.object(worker.time,'sleep') as sleep:
            worker.annotate(self.root,request,lambda:False,lambda:100)
        sleep.assert_not_called()
        self.assertEqual(project.read_json(self.root/'last-sam-run.json')['speed'],100)
        self.assertEqual([e['speed'] for e in events if e['state']=='annotating'],[100])


if __name__=='__main__':unittest.main()
