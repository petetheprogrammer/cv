"""Synthetic fixtures test bookkeeping; they are not evidence of in-game accuracy."""
import hashlib
import io
from contextlib import contextmanager
import json
from pathlib import Path
import sys
import tempfile
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'python'), str(ROOT/'tools/annotation')]
import cv2
import numpy as np
from apollo_cv.pitch_capture import PitchGate, PitchRecorder, RecorderService, ZoneSignal, atomic
from project import atomic_json, read_json
from pitch_data import pitches, select_track, gap_candidates, accept_recovery, export_batch, range_gaps, recovery_detection, discard_outside, trim_image_path
import pitch_worker
import pitch_suggest
import pitch_history
import pitch_automation as automation


class PitchTests(unittest.TestCase):
    def test_whole_queue_keeps_one_resident_model_per_engine_and_skips_finished_pitches(self):
        for ident,index in (('first',3),('second',4)):
            folder,pitch=self.clip(ident);atomic_json(folder/'labels.json',self.labels(pitch,missing=(index,)))
        protected={}
        for ident,review,prelabel in (('approved','approved',False),('excluded','skipped',False),('unlabeled','pending',True)):
            folder,pitch=self.clip(ident);labels=self.labels(pitch,missing=(3,))
            labels.update(review=review,prelabel=prelabel);atomic_json(folder/'labels.json',labels)
            protected[folder/'labels.json']=(folder/'labels.json').read_bytes()
        instances=[];events=[]
        class Resident:
            def __init__(self):self.calls=[];self.closed=False;instances.append(self)
            def predict(self,file,frame,flight,request,engine,emit):
                self.calls.append((engine,frame['sequence']));i=frame['sequence']-1
                return ([] if engine=='model' else [dict(box=[10+i*2,20,13+i*2,23],score=.035)]),{}
            def close(self):self.closed=True
        request=dict(recovery_confidence=.15,threshold=.25,recovery_floor=.01)
        with patch.object(automation,'SuggestionModels',Resident),patch.object(automation,'model_key',side_effect=lambda request,engine:dict(engine=engine)):
            result=automation.recover_adaptive(self.root,request,lambda:False,lambda **v:events.append(v))
            self.assertEqual((result['pitches_checked'],result['checked'],result['remaining']),(2,2,2))
            result=automation.recover_adaptive(self.root,request,lambda:False,lambda **v:events.append(v),engine='sam3')
            self.assertEqual((result['pitches_checked'],result['recovered'],result['remaining']),(2,2,0))
        self.assertEqual(len(instances),2)
        self.assertEqual(instances[0].calls,[('model',4),('model',5)])
        self.assertEqual(instances[1].calls,[('sam3',4),('sam3',5)])
        self.assertTrue(all(instance.closed for instance in instances))
        self.assertEqual({event['pitch_number'] for event in events if 'pitch_number' in event},{1,2})
        for file,contents in protected.items():self.assertEqual(file.read_bytes(),contents)

    def test_adaptive_thresholds_stop_at_floor_and_choose_measured_neighbor_fit(self):
        frame=dict(width=1920,height=1080)
        expected=[100,100,110,110]
        valid=dict(box=[101,100,111,110],score=.035,label=0)
        wrong=dict(box=[600,500,610,510],score=.9)
        candidate,threshold,flags=automation.choose_recovery([wrong,valid],expected,frame,[0,0,1,1],.15,.01)
        self.assertEqual(candidate,valid);self.assertEqual(threshold,.01);self.assertEqual(flags,[])
        self.assertEqual(automation.confidence_steps(.12,.01),[.12,.07,.02,.01])
        with self.assertRaises(ValueError):automation.confidence_steps(.15,0)
        for box,flag in (([90,90,120,120],'size_jump'),([140,100,150,110],'position_jump')):
            result=automation.choose_recovery([dict(box=box,score=.9)],expected,frame,[0,0,1,1],.15,.01)
            self.assertIsNone(result[0]);self.assertIn(flag,result[2])
        ambiguous=automation.choose_recovery([valid,dict(valid,box=[102,100,112,110])],expected,frame,[0,0,1,1],.15,.01)
        self.assertIsNone(ambiguous[0]);self.assertIn('ambiguous_box',ambiguous[2])
        self.assertIn('unbracketed_recovery',automation.choose_recovery([valid],None,frame,[0,0,1,1],.15,.01)[2])

    def test_adaptive_recovery_uses_sam_only_for_remaining_frames_and_retains_human_reviews(self):
        folder,pitch,labels,request=self.suggestion_fixture()
        labels['frames'][0].update(boxes=[],source='manual',review='approved')
        labels['frames'][7].update(boxes=[],review='skipped')
        atomic_json(folder/'labels.json',labels)
        calls=[]
        def predictor(file,frame,flight,request,engine,emit):
            calls.append((engine,frame['sequence']))
            i=frame['sequence']-1
            return ([dict(box=[10+i*2,20,13+i*2,23],score=.035)] if engine=='sam3' or i==3 else []),{}
        request.update(recovery_confidence=.15,threshold=.25,recovery_floor=.01)
        with patch.object(automation,'model_key',return_value={'fixture':1}):
            result=automation.recover_adaptive(self.root,request,lambda:False,lambda **kw:None,predictor=predictor)
            self.assertEqual((result['recovered'],result['remaining']),(1,1))
            result=automation.recover_adaptive(self.root,request,lambda:False,lambda **kw:None,engine='sam3',predictor=predictor)
        self.assertEqual((result['recovered'],result['remaining']),(1,0))
        self.assertEqual(calls,[('model',4),('model',5),('sam3',5)])
        saved=read_json(folder/'labels.json')
        for index in (3,4):
            self.assertIn('low_confidence_recovery',saved['frames'][index]['flags'])
            self.assertIn('recovered_box_check',saved['frames'][index]['flags'])
            self.assertEqual(saved['frames'][index]['review'],'pending')
        self.assertEqual(saved['frames'][0],labels['frames'][0]);self.assertEqual(saved['frames'][7],labels['frames'][7])
        self.assertEqual(saved['frames'][4]['source'],'sam3_recovery')

    def test_adaptive_cache_survives_stop_and_confidence_changes(self):
        folder,pitch,labels,request=self.suggestion_fixture();calls=[]
        def predictor(file,frame,*args):
            calls.append(frame['sequence']);i=frame['sequence']-1
            return [dict(box=[10+i*2,20,13+i*2,23],score=.035)],{}
        request.update(recovery_confidence=.15,recovery_floor=.05)
        with patch.object(automation,'model_key',return_value={'fixture':1}):
            with self.assertRaises(InterruptedError):
                automation.recover_adaptive(self.root,request,lambda:len(calls)>0,lambda **kw:None,predictor=predictor)
            self.assertEqual(read_json(folder/'labels.json'),labels)
            request['recovery_floor']=.01
            result=automation.recover_adaptive(self.root,request,lambda:False,lambda **kw:None,predictor=predictor)
        self.assertEqual(result['recovered'],2);self.assertEqual(calls,[4,5])

    def test_neighbor_audit_flags_size_position_but_preserves_manual_and_approved(self):
        folder,pitch=self.clip();labels=self.labels(pitch)
        labels['frames'][3]['boxes']=[[70,40,74,44]]
        automation.audit_alignment(pitch['frames'],labels)
        self.assertIn('position_jump',labels['frames'][3]['flags'])
        for review,source in (('approved','sam3'),('pending','manual')):
            labels=self.labels(pitch);labels['frames'][3].update(boxes=[[70,40,74,44]],review=review,source=source)
            before=dict(labels['frames'][3]);automation.audit_alignment(pitch['frames'],labels)
            self.assertEqual(labels['frames'][3],before)

    def test_edge_recovery_checks_following_neighbors_without_inventing_a_box(self):
        folder,pitch=self.clip();labels=self.labels(pitch,missing=(0,))
        expected=automation.edge_expectation(pitch['frames'],labels,0)
        for a,b in zip(expected,[10,20,13,23]):self.assertAlmostEqual(a,b,places=5)
        candidate,threshold,flags=automation.choose_recovery([dict(box=[10,20,13,40],score=.2)],expected,pitch['frames'][0],[0,0,1,1],.25,.01)
        self.assertIsNone(candidate);self.assertIn('size_jump',flags)
        for row in labels['frames']:row['flags']=['position_jump']
        self.assertIsNone(automation.edge_expectation(pitch['frames'],labels,0))

    def test_zone_end_uses_sustained_return_and_real_timestamps(self):
        frames=[dict(captured_ns=1_000_000_000+i*20_000_000,zone_score=.9 if i<5 or i>=22 else .1) for i in range(40)]
        frames[15]['zone_score']=.95  # Single-frame flicker is not the end.
        self.assertEqual(automation.zone_return(frames,0,39),22)
        self.assertIsNone(automation.zone_return(frames,0,27))
        self.assertIsNone(automation.zone_return([dict(f,zone_score=.9) for f in frames],0,39))
        self.assertIsNone(automation.zone_return([dict(captured_ns=f['captured_ns']) for f in frames],0,39))
        dropped=[dict(f,captured_ns=f['captured_ns']+(500_000_000 if i>=22 else 0)) for i,f in enumerate(frames)]
        self.assertIsNone(automation.zone_return(dropped,0,39))

    def range_fixture(self):
        folder,pitch=self.clip(count=40)
        for i,frame in enumerate(pitch['frames']):
            frame.update(captured_ns=1_000_000_000+i*20_000_000,zone_score=.9 if i<5 or i>=22 else .1)
        atomic_json(folder/'pitch.json',pitch)
        calls=[]
        def predictor(file,frame,*args):
            i=frame['sequence']-1;calls.append(i)
            return ([dict(box=[10+i*2,20,13+i*2,23],score=.5)] if 10<=i<=20 else []),{}
        return folder,pitch,calls,predictor

    def test_automatic_range_is_editable_preroll_and_zone_end_without_deleting(self):
        folder,pitch,calls,predictor=self.range_fixture()
        with patch.object(automation,'model_key',return_value={'fixture':1}):
            result=automation.find_ranges(self.root,dict(parent='fixture',range_preroll=4),lambda:False,lambda **kw:None,predictor)
        self.assertEqual(result['ranges_ready'],1)
        saved=read_json(folder/'labels.json')
        self.assertEqual((saved['first'],saved['last']),(6,22))
        self.assertTrue(saved['range_start_set'] and saved['range_end_set'] and saved['prelabel'])
        self.assertEqual(len(list((folder/'frames').glob('*.jpg'))),40)
        self.assertEqual(calls,list(range(13)))  # Stop as soon as a moving streak is confirmed.
        saved.update(first=7,last=21);atomic_json(folder/'labels.json',saved)
        with patch.object(automation,'model_key',side_effect=AssertionError('Do not load model for completed ranges')):
            result=automation.find_ranges(self.root,{},lambda:False,lambda **kw:None,predictor)
        self.assertEqual(result['ranges_ready'],0);self.assertEqual(read_json(folder/'labels.json'),saved)

    def test_range_does_not_invent_missing_boundary_and_keeps_manual_start(self):
        folder,pitch,calls,predictor=self.range_fixture()
        labels=self.draft(folder,pitch,first=8,last=39);labels['range_end_set']=False
        atomic_json(folder/'labels.json',labels)
        result=automation.find_ranges(self.root,{},lambda:False,lambda **kw:None,predictor)
        saved=read_json(folder/'labels.json');self.assertEqual((saved['first'],saved['last']),(8,22));self.assertEqual(calls,[])
        # A clip with no observed HUD return needs its end set manually.
        saved.update(range_start_set=False,range_end_set=False,first=0,last=39)
        atomic_json(folder/'labels.json',saved)
        for frame in pitch['frames']:frame['zone_score']=.1
        atomic_json(folder/'pitch.json',pitch)
        with patch.object(automation,'model_key',return_value={'fixture':1}):
            result=automation.find_ranges(self.root,{},lambda:False,lambda **kw:None,predictor)
        saved=read_json(folder/'labels.json')
        self.assertEqual(result['needs_manual'],1);self.assertFalse(saved['range_end_set'])
        self.assertIsNone(pitch_worker.annotation_window(pitch,saved,True))

    def test_range_rejects_stationary_boxes_isolated_detections_and_cancel(self):
        samples=[(i,dict(captured_ns=1_000_000_000+i*20_000_000),[dict(box=[10,10,13,13],score=.9)]) for i in range(20)]
        self.assertIsNone(automation.first_ball_run(samples))
        self.assertIsNone(automation.first_ball_run(samples[:1]+[(1,samples[1][1],[])]+samples[2:3]))
        folder,pitch,calls,predictor=self.range_fixture()
        with patch.object(automation,'model_key',return_value={'fixture':1}):
            with self.assertRaises(InterruptedError):
                automation.find_ranges(self.root,{},lambda:len(calls)>2,lambda **kw:None,predictor)
        self.assertFalse((folder/'labels.json').exists())

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        atomic_json(self.root/'pitch-project.json', {'schema':'apollo.pitch-project/1'})

    def clip(self, ident='clip', session='one', split='train', count=8):
        folder = self.root/'pitches'/ident
        (folder/'frames').mkdir(parents=True)
        frames=[]
        for i in range(count):
            image=np.full((80,120,3),(i*17)%256,dtype=np.uint8)
            path=folder/'frames'/f'{i}.jpg';cv2.imwrite(str(path),image)
            frames.append(dict(sequence=i+1,captured_ns=1_000_000_000+i*8_333_333,
                width=120,height=80,image=f'frames/{i}.jpg',sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
        pitch=dict(schema='apollo.pitch/1',id=ident,session=session,split=split,state='ready',flight=[0,0,1,1],frames=frames)
        atomic_json(folder/'pitch.json',pitch)
        return folder,pitch

    def labels(self,pitch,missing=()):
        proposals=[dict(candidates=[] if i in missing else [[10+i*2,20,13+i*2,23]],scores=[] if i in missing else [.9]) for i in range(len(pitch['frames']))]
        return select_track(pitch['frames'],proposals)

    def suggestion_fixture(self):
        folder,pitch=self.clip();labels=self.labels(pitch,missing=(3,4));atomic_json(folder/'labels.json',labels)
        weights=self.root/'model.onnx';weights.write_bytes(b'fixture')
        model=self.root/'ball.json';atomic_json(model,dict(classes=['ball'],model='model.onnx'))
        request=dict(pitch_id='clip',frame_index=3,sequence=4,suggestion_engine='model',suggestion_confidence=.15,parent=str(model))
        return folder,pitch,labels,request

    def batch_fixture(self):
        folder,pitch=self.clip();labels=self.labels(pitch);labels['review']='approved'
        for row in labels['frames']:row.update(review='approved',flags=[])
        atomic_json(folder/'labels.json',labels)
        result=export_batch(self.root,self.root/'exports'/'first')
        run=self.root/'model-run';run.mkdir()
        recipe=self.root/'combination.json';atomic_json(recipe,dict(sources=[dict(role='added',data=result['data'])]))
        return folder,Path(result['data']),run,recipe

    def test_batch_only_leaves_queue_when_actual_training_registers_it(self):
        import time
        folder,data,run,recipe=self.batch_fixture();original=(folder/'labels.json').read_bytes()
        self.assertEqual(pitch_history.submitted_pitches(self.root),set())
        record=pitch_history.register_batch(data,run,recipe,time.time())
        self.assertEqual(pitch_history.submitted_pitches(self.root),{'clip'})
        with self.assertRaisesRegex(ValueError,'No new approved'):export_batch(self.root,self.root/'exports'/'again')
        with self.assertRaisesRegex(ValueError,'already submitted'):pitch_history.register_batch(data,run,recipe,time.time())
        pitch_history.finish_batch(record,'complete',manifest=str(run/'ball.json'))
        self.assertEqual(read_json(record)['state'],'trained')
        self.assertEqual(pitch_history.submitted_pitches(self.root),{'clip'})
        self.assertEqual((folder/'labels.json').read_bytes(),original)
        self.assertTrue((folder/'frames/0.jpg').exists())

    def test_new_batch_exports_only_new_pitches(self):
        import time
        folder,data,run,recipe=self.batch_fixture()
        record=pitch_history.register_batch(data,run,recipe,time.time());pitch_history.finish_batch(record,'complete')
        other,clip=self.clip('new');labels=self.labels(clip);labels['review']='approved'
        for row in labels['frames']:row.update(review='approved',flags=[])
        atomic_json(other/'labels.json',labels)
        result=export_batch(self.root,self.root/'exports'/'new')
        receipt=read_json(Path(result['data']).parent/'pitch-export.json')
        self.assertEqual({p['id'] for p in receipt['pitches']},{'new'})
        self.assertEqual({frame['pitch'] for frame in receipt['frames']},{'new'})

    def test_failed_cancelled_and_crashed_training_restore_submission(self):
        import time
        folder,data,run,recipe=self.batch_fixture()
        for state in ('error','cancelled'):
            record=pitch_history.register_batch(data,run,recipe,time.time())
            pitch_history.finish_batch(record,state)
            self.assertEqual(pitch_history.submitted_pitches(self.root),set())
        record=pitch_history.register_batch(data,run,recipe,time.time())
        with patch.object(pitch_history,'process_ended',return_value=True):
            self.assertEqual(pitch_history.submitted_pitches(self.root),set())
            result=export_batch(self.root,self.root/'exports'/'retry')
            self.assertEqual(result['counts']['train'],8)
        atomic_json(run/'final-status.json',dict(state='complete'))
        self.assertEqual(pitch_history.submitted_pitches(self.root),{'clip'})

    def test_terminal_failure_recovers_without_history_update(self):
        import time
        folder,data,run,recipe=self.batch_fixture()
        pitch_history.register_batch(data,run,recipe,time.time())
        for state in ('error','cancelled'):
            atomic_json(run/'final-status.json',dict(state=state))
            self.assertEqual(pitch_history.submitted_pitches(self.root),set())

    def test_batch_registration_rejects_changed_review_or_missing_recipe_source(self):
        import time
        folder,data,run,recipe=self.batch_fixture()
        atomic_json(recipe,dict(sources=[]))
        with self.assertRaisesRegex(ValueError,'not included'):pitch_history.register_batch(data,run,recipe,time.time())
        atomic_json(recipe,dict(sources=[dict(role='added',data=str(data))]))
        labels=read_json(folder/'labels.json');labels['frames'][0]['boxes']=[[10,20,14,24]];atomic_json(folder/'labels.json',labels)
        with self.assertRaisesRegex(ValueError,'changed after export'):pitch_history.register_batch(data,run,recipe,time.time())
        self.assertEqual(pitch_history.submitted_pitches(self.root),set())

    def test_trainer_registers_and_finishes_batch_history(self):
        import time
        sys.path.insert(0,str(ROOT/'tools/aim'))
        from train import register_pitch_batches,finish_pitch_batches
        folder,data,run,recipe=self.batch_fixture()
        records=register_pitch_batches([data],run,recipe,time.time())
        self.assertEqual(pitch_history.submitted_pitches(self.root),{'clip'})
        finish_pitch_batches(records,'error',message='fixture failure')
        self.assertEqual(pitch_history.submitted_pitches(self.root),set())
        self.assertEqual(read_json(records[0])['message'],'fixture failure')
        with self.assertRaisesRegex(ValueError,'already submitted'):register_pitch_batches([data,data],run,recipe,time.time())
        self.assertEqual(pitch_history.submitted_pitches(self.root),set())

    def test_frame_suggestion_only_changes_requested_row_and_requires_review(self):
        folder,pitch,labels,request=self.suggestion_fixture()
        other,other_pitch=self.clip('other');atomic_json(other/'labels.json',self.labels(other_pitch))
        untouched=(other/'labels.json').read_bytes()
        candidates=[dict(box=[10,20,14,24],score=.4),dict(box=[30,40,34,44],score=.7),
                    dict(box=[0,0,119,79],score=.99),dict(box=[30,40,34,44],score=.95,label=1)]
        with patch.object(pitch_suggest,'predict',return_value=(candidates,{})) as predict:
            result=pitch_suggest.suggest(self.root,request)
        saved=read_json(folder/'labels.json');row=saved['frames'][3]
        self.assertEqual(row['boxes'],[[30,40,34,44]]);self.assertEqual(row['review'],'pending')
        self.assertIn('single_frame_box_check',row['flags']);self.assertEqual(row['source'],'frame_suggestion')
        self.assertEqual(result['candidate_count'],2);self.assertTrue(result['found'])
        for i in (0,1,2,4,5,6,7):self.assertEqual(saved['frames'][i],labels['frames'][i])
        self.assertEqual((other/'labels.json').read_bytes(),untouched);self.assertEqual(predict.call_count,1)

    def test_resident_sam_reuses_model_for_distinct_images_and_reloads_changed_weights(self):
        folder,pitch=self.clip();events=[]
        from unittest.mock import Mock
        fake_torch=Mock();annotator=Mock();annotator.identity={'test':True};annotator.predict.return_value=([[10,20,14,24]],[.8])
        with patch.dict(sys.modules,{'torch':fake_torch}),patch('sam3_backend.Sam3Annotator',return_value=annotator) as create,patch.object(pitch_suggest,'model_key',return_value={'version':1}) as key:
            models=pitch_suggest.SuggestionModels()
            for frame in pitch['frames'][:2]:
                models.predict(folder/frame['image'],frame,pitch['flight'],{'model':'fixture'},'sam3',lambda **value:events.append(value))
            self.assertEqual(create.call_count,1);self.assertEqual(annotator.predict.call_count,2);self.assertEqual(models.loads,1)
            self.assertEqual(fake_torch.set_num_interop_threads.call_count,1)
            key.return_value={'version':2};frame=pitch['frames'][2]
            models.predict(folder/frame['image'],frame,pitch['flight'],{'model':'fixture'},'sam3',lambda **v:None)
            self.assertEqual(create.call_count,2);self.assertEqual(models.loads,2)
            self.assertEqual(fake_torch.set_num_interop_threads.call_count,1)
            models.close();self.assertIsNone(models.model);fake_torch.cuda.empty_cache.assert_called()
        self.assertTrue(any('already loaded' in v.get('message','') for v in events))

    def test_suggestion_session_reuses_backend_for_different_frames_without_idle_lock(self):
        folder,pitch,labels,request=self.suggestion_fixture()
        from unittest.mock import Mock
        models=Mock();models.loads=1;models.predict.return_value=([dict(box=[10,20,14,24],score=.8)],{})
        first=self.root/'first.json';second=self.root/'second.json';cancel=self.root/'cancel'
        atomic_json(first,dict(request,suggestion_id='first'))
        atomic_json(second,dict(request,frame_index=4,sequence=5,suggestion_id='second'))
        stream=io.StringIO(json.dumps(dict(command='suggest',request=str(second),cancel=str(cancel)))+'\n'+json.dumps(dict(command='shutdown'))+'\n')
        events=[]
        def send(**value):
            events.append(value)
            if value['state']=='complete':
                with pitch_worker.project_lock(self.root):pass
        result=pitch_worker.suggestion_session(self.root,first,cancel,stream=stream,send=send,models=models)
        self.assertEqual(result,0);models.close.assert_called_once();self.assertEqual(models.predict.call_count,2)
        completed=[v for v in events if v['state']=='complete']
        self.assertEqual([v['request_id'] for v in completed],['first','second'])
        self.assertEqual(len({v['result']['session_pid'] for v in completed}),1)
        self.assertTrue(all(not v['result']['cached'] for v in completed))
        saved=read_json(folder/'labels.json')['frames']
        for i in (0,1,2,5,6,7):self.assertEqual(saved[i],labels['frames'][i])
        for i in (3,4):self.assertEqual(saved[i]['review'],'pending');self.assertEqual(len(saved[i]['boxes']),1)

    def test_suggestion_session_cancellation_and_idle_timeout_release_model(self):
        folder,pitch,labels,request=self.suggestion_fixture()
        from unittest.mock import Mock
        path=self.root/'job.json';atomic_json(path,request);cancel=self.root/'cancel';cancel.touch();events=[]
        models=Mock();models.loads=0
        code=pitch_worker.suggestion_session(self.root,path,cancel,stream=io.StringIO(''),send=lambda **v:events.append(v),models=models)
        self.assertEqual(code,2);self.assertEqual(events[-1]['state'],'cancelled');models.predict.assert_not_called();models.close.assert_called_once()
        self.assertEqual(read_json(folder/'labels.json'),labels)
        cancel.unlink();models.reset_mock();models.predict.return_value=([],{})
        # An open pipe without a new request exits after the idle timeout.
        import os
        reader,writer=os.pipe()
        try:
            with os.fdopen(reader,'r') as stream:
                code=pitch_worker.suggestion_session(self.root,path,cancel,stream=stream,send=lambda **v:None,models=models,idle_seconds=.01)
                self.assertEqual(code,0);models.close.assert_called_once()
        finally:os.close(writer)

    def test_confidence_retry_reuses_predictions_even_after_a_miss(self):
        folder,pitch,labels,request=self.suggestion_fixture();request['suggestion_confidence']=.6
        with patch.object(pitch_suggest,'predict',return_value=([dict(box=[10,20,14,24],score=.08)],{})) as predict:
            self.assertFalse(pitch_suggest.suggest(self.root,request)['found'])
            request['suggestion_confidence']=.05
            result=pitch_suggest.suggest(self.root,request)
            self.assertTrue(result['found']);self.assertTrue(result['cached']);self.assertEqual(predict.call_count,1)
            request['suggestion_confidence']=.9
            result=pitch_suggest.suggest(self.root,request)
            self.assertFalse(result['found']);self.assertIn('Previous suggestion kept',result['message'])
            self.assertEqual(read_json(folder/'labels.json')['frames'][3]['boxes'],[[10,20,14,24]])

    def test_suggestion_protects_accepted_excluded_manual_and_existing_sam_boxes(self):
        folder,pitch,labels,request=self.suggestion_fixture()
        for changes in (dict(review='approved'),dict(review='skipped'),dict(source='manual',boxes=[[10,20,14,24]]),dict(source='sam3',boxes=[[10,20,14,24]])):
            current=json.loads(json.dumps(labels));current['frames'][3].update(changes);atomic_json(folder/'labels.json',current)
            before=(folder/'labels.json').read_bytes()
            with self.subTest(changes=changes),patch.object(pitch_suggest,'predict') as predict:
                with self.assertRaisesRegex(ValueError,'Existing edits'):pitch_suggest.suggest(self.root,request)
                predict.assert_not_called();self.assertEqual((folder/'labels.json').read_bytes(),before)
        for changes in (dict(review='approved'),dict(review='skipped'),dict(prelabel=True)):
            current=dict(labels,**changes);atomic_json(folder/'labels.json',current)
            with self.assertRaisesRegex(ValueError,'Existing edits'):pitch_suggest.suggest(self.root,request)

    def test_suggestion_rejects_changed_selection_and_source(self):
        folder,pitch,labels,request=self.suggestion_fixture();labels.update(first=3,last=4);atomic_json(folder/'labels.json',labels)
        for changes in (dict(sequence=999),dict(frame_index=2,sequence=3),dict(frame_index=8,sequence=9),dict(pitch_id='../clip')):
            with self.subTest(changes=changes),self.assertRaises(ValueError):pitch_suggest.suggest(self.root,dict(request,**changes))
        (folder/pitch['frames'][3]['image']).write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError,'changed since capture'):pitch_suggest.suggest(self.root,request)

    def test_suggestion_cancel_or_concurrent_review_never_overwrites(self):
        folder,pitch,labels,request=self.suggestion_fixture();original=(folder/'labels.json').read_bytes();calls=[]
        def infer(*args):calls.append(1);return [dict(box=[10,20,14,24],score=.8)],{}
        with patch.object(pitch_suggest,'predict',side_effect=infer):
            with self.assertRaises(InterruptedError):pitch_suggest.suggest(self.root,request,lambda:bool(calls))
        self.assertEqual((folder/'labels.json').read_bytes(),original)
        def edited(*args):
            labels['frames'][4].update(review='approved',source='manual');atomic_json(folder/'labels.json',labels)
            return [dict(box=[10,20,14,24],score=.8)],{}
        with patch.object(pitch_suggest,'predict',side_effect=edited):
            with self.assertRaisesRegex(ValueError,'edited while processing'):pitch_suggest.suggest(self.root,request)
        self.assertEqual(read_json(folder/'labels.json'),labels)

    def test_suggestion_cache_invalidates_for_new_model_window_and_engine(self):
        folder,pitch,labels,request=self.suggestion_fixture()
        with patch.object(pitch_suggest,'predict',return_value=([],{})) as predict:
            pitch_suggest.suggest(self.root,request);pitch_suggest.suggest(self.root,request)
            self.assertEqual(predict.call_count,1)
            model=read_json(request['parent']);model['version']=2;atomic_json(request['parent'],model)
            pitch_suggest.suggest(self.root,request);self.assertEqual(predict.call_count,2)
            pitch['flight']=[.1,.1,.9,.9];atomic_json(folder/'pitch.json',pitch)
            pitch_suggest.suggest(self.root,request);self.assertEqual(predict.call_count,3)
            request['suggestion_engine']='sam3'
            with patch.object(pitch_suggest,'model_key',return_value=dict(sam='fixture')):
                pitch_suggest.suggest(self.root,request);pitch_suggest.suggest(self.root,request)
            self.assertEqual(predict.call_count,4)

    def test_suggestion_filters_outside_window_without_inventing_a_box(self):
        folder,pitch,labels,request=self.suggestion_fixture();pitch['flight']=[.3,.3,.7,.7];atomic_json(folder/'pitch.json',pitch)
        candidates=[dict(box=[10,20,14,24],score=.9),dict(box=[30,40,34,44],score=float('nan'))]
        with patch.object(pitch_suggest,'predict',return_value=(candidates,{})):
            result=pitch_suggest.suggest(self.root,request)
        self.assertFalse(result['found']);saved=read_json(folder/'labels.json')['frames'][3]
        self.assertEqual(saved['boxes'],[]);self.assertEqual(saved['review'],'pending')

    def duplicate_reviews(self, boxes, ident='clip', session='one', split='train'):
        folder,pitch=self.clip(ident,session,split,count=len(boxes))
        for frame in pitch['frames'][1:]:
            frame.update(image=pitch['frames'][0]['image'],sha256=pitch['frames'][0]['sha256'])
        atomic_json(folder/'pitch.json',pitch)
        labels=self.labels(pitch);labels.update(review='approved',first=0,last=len(boxes)-1)
        for row,box in zip(labels['frames'],boxes):
            row.update(boxes=[] if box is None else [box],source='manual',review='approved',flags=[])
        atomic_json(folder/'labels.json',labels)
        return folder,pitch,labels

    def draft(self,folder,pitch,first=2,last=4):
        labels=dict(schema='apollo.pitch-labels/1',review='pending',prelabel=True,range_edited=True,
            range_start_set=True,range_end_set=True,first=first,last=last,
            frames=[dict(sequence=f['sequence'],boxes=[],flags=[],source='unlabeled',review='pending') for f in pitch['frames']])
        atomic_json(folder/'labels.json',labels)
        return labels

    @contextmanager
    def sam_fixture(self,fail=False):
        calls=[];loads=[];model_folder=self.root/'model';model_folder.mkdir(exist_ok=True)
        class Model:
            identity={'fixture':True}
            def __init__(self,*args):loads.append(1)
            def predict(self,image,prompt,threshold):
                calls.append(image.getpixel((0,0))[0])
                if fail:raise RuntimeError('fixture inference failure')
                return [[10,20,13,23]],[.9]
        torch=SimpleNamespace(set_num_threads=lambda n:None,set_num_interop_threads=lambda n:None)
        with patch('sam3_backend.Sam3Annotator',Model),patch('sam3_backend.model_identity',lambda path:dict(fixture=True)),patch.dict(sys.modules,{'torch':torch}),patch.object(pitch_worker,'emit',lambda **kw:None):
            yield dict(model=str(model_folder),threshold=.25,require_ranges=True,discard_outside=True),calls,loads

    def test_unselected_pitches_wait_without_loading_sam(self):
        folder,pitch=self.clip();labels=self.draft(folder,pitch);labels['range_end_set']=False
        atomic_json(folder/'labels.json',labels);self.clip('unselected')
        with self.sam_fixture() as (request,calls,loads):
            result=pitch_worker.annotate(self.root,request,lambda:False)
        self.assertEqual(result['labeled_pitches'],0);self.assertEqual(loads,[])
        self.assertEqual(len(list((folder/'frames').glob('*.jpg'))),8)
        self.assertTrue(read_json(folder/'labels.json')['prelabel'])

    def test_selected_range_only_and_deletion_after_success(self):
        folder,pitch=self.clip();self.draft(folder,pitch)
        originals={i:(folder/f['image']).read_bytes() for i,f in enumerate(pitch['frames'])}
        with self.sam_fixture() as (request,calls,loads):result=pitch_worker.annotate(self.root,request,lambda:False)
        self.assertEqual(calls,[34,51,68]);self.assertEqual(result['frames'],3)
        self.assertEqual(result['discarded_frames'],5);self.assertGreater(result['removed_bytes'],0)
        saved=read_json(folder/'pitch.json');labels=read_json(folder/'labels.json')
        self.assertEqual(saved['retained_range'],[2,4]);self.assertEqual(saved['trim']['state'],'complete')
        self.assertEqual(len(labels['frames']),8);self.assertEqual(labels['sam_range'],[2,4])
        self.assertEqual([r['sequence'] for r in labels['proposals']],[3,4,5])
        for i,frame in enumerate(saved['frames']):
            path=folder/frame['image']
            if 2<=i<=4:self.assertEqual(path.read_bytes(),originals[i])
            else:self.assertFalse(path.exists());self.assertTrue(frame['discarded'])
        for row in labels['frames'][2:5]:row.update(flags=[],review='approved')
        labels['review']='approved';atomic_json(folder/'labels.json',labels)
        self.assertEqual(export_batch(self.root,self.root/'export')['counts']['train'],3)

    def test_failed_or_cancelled_sam_never_deletes_recorded_frames(self):
        folder,pitch=self.clip();draft=self.draft(folder,pitch)
        with self.sam_fixture(fail=True) as (request,calls,loads):
            with self.assertRaisesRegex(RuntimeError,'inference'):pitch_worker.annotate(self.root,request,lambda:False)
        self.assertEqual(read_json(folder/'labels.json'),draft)
        with self.sam_fixture() as (request,calls,loads):
            with self.assertRaises(InterruptedError):pitch_worker.annotate(self.root,request,lambda:len(calls)>=1)
        self.assertEqual(len(list((folder/'frames').glob('*.jpg'))),8)
        self.assertNotIn('trim',read_json(folder/'pitch.json'))

    def test_cleanup_retries_after_labels_saved_without_rerunning_sam(self):
        folder,pitch=self.clip();self.draft(folder,pitch)
        with self.sam_fixture() as (request,calls,loads):
            with patch.object(pitch_worker,'discard_outside',side_effect=InterruptedError('stopped before cleanup')):
                with self.assertRaises(InterruptedError):pitch_worker.annotate(self.root,request,lambda:False)
            self.assertFalse(read_json(folder/'labels.json')['prelabel'])
            self.assertEqual(len(list((folder/'frames').glob('*.jpg'))),8)
            pitch_worker.annotate(self.root,request,lambda:False)
            self.assertEqual(loads,[1]);self.assertEqual(len(calls),3)
        self.assertEqual(len(list((folder/'frames').glob('*.jpg'))),3)

    def test_partial_cleanup_resumes_and_never_deletes_selected_frames(self):
        folder,pitch=self.clip();self.draft(folder,pitch);deleted=[];real_unlink=Path.unlink
        def tracked_unlink(path,*args,**kw):
            value=real_unlink(path,*args,**kw)
            if path.suffix=='.jpg':deleted.append(path)
            return value
        with self.sam_fixture() as (request,calls,loads),patch.object(Path,'unlink',tracked_unlink):
            with self.assertRaises(InterruptedError):pitch_worker.annotate(self.root,request,lambda:bool(deleted))
            self.assertEqual(read_json(folder/'pitch.json')['trim']['state'],'pending')
            self.assertEqual(len(deleted),1)
            pitch_worker.annotate(self.root,request,lambda:False)
            self.assertEqual(loads,[1]);self.assertEqual(len(calls),3)
        self.assertEqual(read_json(folder/'pitch.json')['trim']['state'],'complete')
        self.assertEqual({p.name for p in deleted},{'0.jpg','1.jpg','5.jpg','6.jpg','7.jpg'})

    def test_keep_originals_and_range_expansion_preserve_manual_reviews(self):
        folder,pitch=self.clip();labels=self.draft(folder,pitch)
        labels['frames'][3].update(source='manual',boxes=[[30,30,34,34]],flags=['edited_check'])
        labels['frames'][4].update(review='skipped');atomic_json(folder/'labels.json',labels)
        with self.sam_fixture() as (request,calls,loads):
            request['discard_outside']=False
            pitch_worker.annotate(self.root,request,lambda:False)
            self.assertEqual(calls,[34])
            saved=read_json(folder/'labels.json');saved.update(first=1,last=5);atomic_json(folder/'labels.json',saved)
            pitch_worker.annotate(self.root,request,lambda:False)
            self.assertEqual(calls,[34,17,85],'Expanded range reuses the selected cache and keeps manual decisions')
        updated=read_json(folder/'labels.json')
        self.assertEqual(updated['frames'][3],labels['frames'][3]);self.assertEqual(updated['frames'][4],labels['frames'][4])
        self.assertEqual(len(list((folder/'frames').glob('*.jpg'))),8)
        self.assertEqual(updated['sam_range'],[1,5])

    def test_removed_range_cannot_be_expanded(self):
        folder,pitch=self.clip();self.draft(folder,pitch)
        with self.sam_fixture() as (request,calls,loads):
            pitch_worker.annotate(self.root,request,lambda:False)
            labels=read_json(folder/'labels.json');labels['first']=1;atomic_json(folder/'labels.json',labels)
            with self.assertRaisesRegex(ValueError,'discarded'):pitch_worker.annotate(self.root,request,lambda:False)

    def test_shared_image_selected_path_is_protected_and_deletion_paths_are_bounded(self):
        folder,pitch=self.clip();pitch['frames'][0].update(image=pitch['frames'][2]['image'],sha256=pitch['frames'][2]['sha256'])
        atomic_json(folder/'pitch.json',pitch);self.draft(folder,pitch)
        with self.sam_fixture() as (request,calls,loads):pitch_worker.annotate(self.root,request,lambda:False)
        self.assertTrue((folder/'frames/2.jpg').exists())
        for target in ('../outside.jpg','labels.json','other.jpg','frames/../other.jpg'):
            with self.subTest(target=target),self.assertRaises(ValueError):trim_image_path(folder,target)

    def test_changed_outside_image_aborts_cleanup_without_deleting_anything(self):
        folder,pitch=self.clip();self.draft(folder,pitch)
        (folder/'frames/7.jpg').write_bytes(b'changed')
        with self.sam_fixture() as (request,calls,loads):
            with self.assertRaisesRegex(ValueError,'outside frame changed'):pitch_worker.annotate(self.root,request,lambda:False)
        self.assertFalse(read_json(folder/'labels.json')['prelabel'])
        self.assertEqual(len(list((folder/'frames').glob('*.jpg'))),8)

    def test_zone_and_gate(self):
        image=np.zeros((400,600,3),np.uint8)
        cv2.rectangle(image,(201,101),(399,299),(255,255,255),3)
        signal=ZoneSignal(image,[1/3,.25,2/3,.75])
        self.assertGreater(signal.score(image),.9)
        self.assertLess(signal.score(np.zeros_like(image)),.38)
        with self.assertRaises(ValueError): signal.score(image[:200])
        gate=PitchGate()
        for t in (0,.1,.2,.31): self.assertIsNone(gate.step(t,1))
        self.assertEqual(gate.phase,'armed')
        gate.step(.4,0);gate.step(.45,1) # flicker must not open a pitch
        self.assertEqual(gate.phase,'armed')
        gate.step(.5,0);self.assertEqual(gate.step(.63,0),'start')
        gate.step(1.0,1);self.assertEqual(gate.step(1.31,1),'finish')

    def test_calibration_rejects_edges_without_four_sides(self):
        image=np.zeros((400,600,3),np.uint8)
        for y in range(100,300,10):cv2.line(image,(200,y),(400,y),(255,255,255),1)
        with self.assertRaisesRegex(ValueError,'four sides'):ZoneSignal(image,[1/3,.25,2/3,.75])

    def test_transient_windows_reader_lock_does_not_abort_save(self):
        real_replace=Path.replace;calls=[]
        def temporarily_locked(path,destination):
            calls.append(1)
            if len(calls)<4:raise PermissionError('Windows reader holds destination')
            return real_replace(path,destination)
        with patch.object(Path,'replace',temporarily_locked):atomic(self.root/'status.json',dict(saved=True))
        self.assertTrue(read_json(self.root/'status.json')['saved'])
        self.assertEqual(len(calls),4)

    def test_annotation_resumes_completed_frames_and_keeps_manual_edits(self):
        folder,pitch=self.clip(count=4)
        duplicate=dict(pitch['frames'][-1],sequence=5,captured_ns=pitch['frames'][-1]['captured_ns']+8_333_333)
        pitch['frames'].append(duplicate);atomic_json(folder/'pitch.json',pitch)
        model_folder=self.root/'model';model_folder.mkdir()
        request=dict(model=str(model_folder),threshold=.25)
        calls=[]
        class Model:
            identity={'fixture':True}
            def __init__(self,*args):pass
            def predict(self,image,prompt,threshold):
                calls.append(threshold);return [[10,20,13,23]],[.9]
        torch=SimpleNamespace(set_num_threads=lambda n:None,set_num_interop_threads=lambda n:None)
        with patch('sam3_backend.Sam3Annotator',Model),patch('sam3_backend.model_identity',lambda path:dict(fixture=True)),patch.dict(sys.modules,{'torch':torch}),patch.object(pitch_worker,'emit',lambda **kw:None):
            with self.assertRaises(InterruptedError):pitch_worker.annotate(self.root,request,lambda:len(calls)>=2)
            self.assertFalse((folder/'labels.json').exists())
            pitch_worker.annotate(self.root,request,lambda:False)
            self.assertEqual(len(calls),4,'Only two unfinished frames need inference on resume')
            self.assertEqual(len(read_json(folder/'labels.json')['frames']),5,'Identical images reuse inference while retaining their source timestamps and labels')
            labels=read_json(folder/'labels.json');labels['frames'][0].update(source='manual',boxes=[[30,30,34,34]],flags=['edited_check'])
            labels.update(range_edited=True,first=1,last=2)
            atomic_json(folder/'labels.json',labels)
            request['threshold']=.3
            pitch_worker.annotate(self.root,request,lambda:False)
            self.assertEqual(read_json(folder/'labels.json')['frames'][0]['boxes'],[[30,30,34,34]])
            self.assertEqual((read_json(folder/'labels.json')['first'],read_json(folder/'labels.json')['last']),(1,2))

    def test_inactive_recorder_never_starts_a_thread_or_holds_a_frame(self):
        service = RecorderService()
        service.command(dict(operation='stop'))
        service.offer((1, 1_000_000_000, object()))
        self.assertFalse(service.samples)
        self.assertIsNone(service.thread)
        service.close()
        service.command(dict(operation='start'))
        self.assertIsNone(service.thread)

    def test_slow_recording_bounds_frames_and_keeps_session_changes_ordered(self):
        entered, resume, processed, closed = (threading.Event() for _ in range(4))
        events = []

        class Recorder:
            def __init__(self, config, frame):
                self.session = config['session']

            def feed(self, sequence, captured_ns, frame, dropped):
                events.append((self.session, sequence, dropped))
                if self.session == 'one':
                    entered.set()
                    resume.wait(3)
                else:
                    processed.set()

            def close(self, reason='stopped'):
                events.append((self.session, reason))
                if self.session == 'two':
                    closed.set()

        service = RecorderService()
        with patch('apollo_cv.pitch_capture.PitchRecorder', Recorder):
            try:
                service.command(dict(operation='start', session='one'))
                service.offer((1, 1_000_000_000, object()))
                self.assertTrue(entered.wait(2))
                for sequence in range(2, 15):
                    service.offer((sequence, 2_000_000_000, object()))
                self.assertEqual(len(service.samples), 12)
                self.assertEqual(service.dropped, 1)
                service.command(dict(operation='stop'))
                self.assertFalse(service.samples)
                service.command(dict(operation='start', session='two'))
                service.offer((15, 3_000_000_000, object()))
                resume.set()
                self.assertTrue(processed.wait(2))
                service.command(dict(operation='stop'))
                self.assertTrue(closed.wait(2))
                self.assertFalse(service.requested)
            finally:
                resume.set()
                service.close()
        self.assertFalse(service.thread.is_alive())
        self.assertEqual(events, [('one', 1, 0), ('one', 'stopped'),
                                  ('two', 15, 1), ('two', 'stopped')])

    def test_recorder_keeps_preroll_and_capture_times(self):
        image=np.zeros((80,120,3),np.uint8)
        config=dict(project=str(self.root),session='one',split='train',zone=[0,0,1,1],flight=[0,0,1,1])
        with patch('apollo_cv.pitch_capture.ZoneSignal') as zone:
            zone.return_value.bounds=[0,0,1,1]
            zone.return_value.score.side_effect=[1]*6+[0]*12+[1]*6
            recorder=PitchRecorder(config,image)
            for i in range(24):recorder.feed(i+1,1_000_000_000+i*100_000_000,image)
            recorder.close()
        saved=pitches(self.root)
        self.assertEqual(len(saved),1)
        self.assertEqual(saved[0][1]['state'],'ready')
        self.assertLess(saved[0][1]['frames'][0]['captured_ns'],1_600_000_000)
        ok, expected = cv2.imencode('.jpg', image, [cv2.IMWRITE_JPEG_QUALITY, 94])
        self.assertTrue(ok)
        for entry in saved[0][1]['frames']:
            self.assertEqual((saved[0][0]/entry['image']).read_bytes(), expected.tobytes())
            self.assertEqual(entry['sha256'], hashlib.sha256(expected).hexdigest())
        self.assertEqual(read_json(self.root/'capture-status.json')['state'],'stopped')

    def test_interrupted_journal_recovers_only_committed_lines(self):
        folder,pitch=self.clip()
        frames=pitch['frames'];pitch.update(frames=[],state='recording')
        atomic_json(folder/'pitch.json',pitch)
        (folder/'frames.jsonl').write_bytes(('\n'.join(json.dumps(f) for f in frames)+'\n{"incomplete":').encode())
        recovered=pitches(self.root)[0][1]
        self.assertEqual(recovered['frames'],frames)
        self.assertEqual(read_json(folder/'pitch.json')['state'],'interrupted')

    def test_gap_recovery_requires_both_streaks_and_real_candidate(self):
        _,pitch=self.clip(count=9)
        labels=self.labels(pitch,missing=(3,4))
        gaps=gap_candidates(pitch['frames'],labels)
        self.assertEqual([i for i,_ in gaps],[3,4])
        expected=gaps[0][1]
        candidate=SimpleNamespace(box=expected,confidence=.8)
        self.assertIs(accept_recovery([candidate],expected,120,80),candidate)
        self.assertIsNone(accept_recovery([],expected,120,80))
        self.assertIsNone(accept_recovery([candidate,candidate],expected,120,80))
        labels['frames'][2]['flags']=['position_jump']
        self.assertEqual(gap_candidates(pitch['frames'],labels),[])

    def test_timestamp_gap_is_flagged(self):
        _,pitch=self.clip()
        for frame in pitch['frames'][4:]:frame['captured_ns']+=100_000_000
        labels=self.labels(pitch)
        self.assertIn('capture_gap',labels['frames'][4]['flags'])

    def test_range_gaps_include_long_gaps_and_edges_but_keep_manual_and_reviewed_frames(self):
        folder,pitch=self.clip(count=8);labels=self.labels(pitch,missing=tuple(range(8)))
        for i,frame in enumerate(pitch['frames']):frame['captured_ns']=1_000_000_000+i*100_000_000
        labels.update(first=1,last=6)
        labels['frames'][2].update(source='manual',boxes=[[10,20,14,24]])
        labels['frames'][3].update(review='approved',source='manual')
        labels['frames'][4].update(source='manual') # A deliberately erased box must stay erased.
        labels['frames'][5].update(review='skipped')
        self.assertEqual(list(range_gaps(pitch['frames'],labels)),[(1,None),(6,None)])
        self.assertEqual(gap_candidates(pitch['frames'],labels),[])
        labels['frames'][6]['sequence']=999
        with self.assertRaisesRegex(ValueError,'sequence'):list(range_gaps(pitch['frames'],labels))

    def test_range_recovery_requires_real_unique_ball_in_flight_window(self):
        frame=dict(width=1920,height=1080);flight=[.25,.15,.75,.95]
        good=SimpleNamespace(box=[900,500,908,508],confidence=.8,label=0)
        outside=SimpleNamespace(box=[100,500,108,508],confidence=.9,label=0)
        huge=SimpleNamespace(box=[500,200,1200,900],confidence=.99,label=0)
        weak=SimpleNamespace(box=good.box,confidence=.05,label=0)
        self.assertIs(recovery_detection([good,outside,huge,weak],None,frame,flight,.15),good)
        self.assertIsNone(recovery_detection([],None,frame,flight,.15))
        self.assertIsNone(recovery_detection([good,good],None,frame,flight,.15))
        self.assertIsNone(recovery_detection([good],[500,500,508,508],frame,flight,.15))

    def test_range_worker_scopes_one_pitch_and_keeps_edits_and_review_decisions(self):
        folder,pitch=self.clip();pitch['flight']=[0,0,1,1];atomic_json(folder/'pitch.json',pitch)
        labels=self.labels(pitch,missing=tuple(range(8)));labels.update(first=1,last=6)
        labels['frames'][2].update(source='manual',boxes=[[10,20,14,24]])
        labels['frames'][3].update(review='approved',source='manual',flags=[])
        labels['frames'][4].update(source='manual')
        labels['frames'][5].update(review='skipped')
        atomic_json(folder/'labels.json',labels)
        other,other_pitch=self.clip('other','other');atomic_json(other/'labels.json',self.labels(other_pitch,missing=(2,)))
        untouched=(other/'labels.json').read_bytes()
        manifest=self.root/'ball.json';atomic_json(manifest,dict(classes=['ball']))
        calls=[]
        class Model:
            def __init__(self,path):self.path=path
            def detect(self,image,settings):
                calls.append(int(image[0,0,0]));return [SimpleNamespace(box=[10,20,14,24],confidence=.8)] if len(calls)==1 else []
        request=dict(parent=str(manifest),pitch_id='clip',recovery_mode='range')
        with patch.dict(sys.modules,{'aim_engine':SimpleNamespace(Detector=Model,Settings=lambda **kw:SimpleNamespace(**kw))}),patch.object(pitch_worker,'emit',lambda **kw:None):
            result=pitch_worker.recover(self.root,request,lambda:False)
        updated=read_json(folder/'labels.json')
        self.assertEqual((result['checked'],result['recovered'],result['remaining']),(2,1,1))
        self.assertEqual(updated['frames'][1]['source'],'current_model')
        self.assertEqual(updated['frames'][1]['review'],'pending')
        self.assertIn('recovered_box_check',updated['frames'][1]['flags'])
        self.assertEqual(updated['frames'][6]['boxes'],[])
        self.assertEqual(updated['frames'][6]['recovery_attempt']['result'],'missing_or_ambiguous')
        for i in (0,2,3,4,5,7):self.assertEqual(updated['frames'][i],labels['frames'][i])
        self.assertEqual((other/'labels.json').read_bytes(),untouched)
        self.assertEqual((updated['first'],updated['last']),(1,6))

    def test_range_worker_saves_before_cancel_and_reuses_exact_images(self):
        folder,pitch=self.clip(count=3);pitch['flight']=[0,0,1,1]
        for frame in pitch['frames'][1:]:frame.update(image=pitch['frames'][0]['image'],sha256=pitch['frames'][0]['sha256'])
        atomic_json(folder/'pitch.json',pitch)
        labels=self.labels(pitch,missing=(0,1,2));atomic_json(folder/'labels.json',labels)
        manifest=self.root/'ball.json';atomic_json(manifest,dict(classes=['ball']))
        calls=[];progress=[]
        class Model:
            def __init__(self,path):pass
            def detect(self,image,settings):calls.append(1);return [SimpleNamespace(box=[10,20,14,24],confidence=.8)]
        request=dict(parent=str(manifest),pitch_id='clip',recovery_mode='range')
        with patch.dict(sys.modules,{'aim_engine':SimpleNamespace(Detector=Model,Settings=lambda **kw:SimpleNamespace(**kw))}),patch.object(pitch_worker,'emit',lambda **kw:progress.append(kw)):
            with self.assertRaises(InterruptedError):pitch_worker.recover(self.root,request,lambda:any(p.get('done')==1 for p in progress))
            self.assertTrue(read_json(folder/'labels.json')['frames'][0]['boxes'])
            self.assertFalse(read_json(folder/'labels.json')['frames'][1]['boxes'])
            result=pitch_worker.recover(self.root,request,lambda:False)
        self.assertEqual(result['recovered'],2)
        self.assertEqual(len(calls),2,'The second run infers one image for two exact-duplicate missing frames')

    def test_session_cannot_cross_splits(self):
        self.clip();self.clip('two','ONE','valid')
        with self.assertRaisesRegex(ValueError,'crosses'):pitches(self.root)

    def test_export_only_approved_range_and_frames(self):
        folder,pitch=self.clip();labels=self.labels(pitch)
        labels.update(review='approved',first=1,last=6)
        for row in labels['frames']:row.update(review='approved',flags=[])
        labels['frames'][3]['review']='skipped'
        atomic_json(folder/'labels.json',labels)
        pending,pending_pitch=self.clip('pending','other')
        atomic_json(pending/'labels.json',self.labels(pending_pitch))
        result=export_batch(self.root,self.root/'export')
        self.assertEqual(result['counts']['train'],5)
        receipt=read_json(self.root/'export/pitch-export.json')
        self.assertEqual(len(receipt['frames']),5)
        self.assertEqual(receipt['frames'][0]['annotation']['source'],'sam3')
        self.assertTrue(all(p.read_text().startswith('0 ') for p in (self.root/'export/train/labels').glob('*.txt')))

    def test_export_rejects_unresolved_and_tampered_frames(self):
        folder,pitch=self.clip();labels=self.labels(pitch,missing=(3,))
        labels['review']='approved'
        for row in labels['frames']:row['review']='approved'
        atomic_json(folder/'labels.json',labels)
        with self.assertRaisesRegex(ValueError,'unresolved'):export_batch(self.root,self.root/'a')
        labels['frames'][3].update(flags=[],review='skipped')
        atomic_json(folder/'labels.json',labels)
        (folder/pitch['frames'][0]['image']).write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError,'changed'):export_batch(self.root,self.root/'b')

    def test_export_rejects_truncated_labels(self):
        folder,pitch=self.clip();labels=self.labels(pitch)
        labels.update(review='approved',frames=labels['frames'][:-1])
        atomic_json(folder/'labels.json',labels)
        with self.assertRaisesRegex(ValueError,'no longer matches'):export_batch(self.root,self.root/'export')

    def test_export_deduplicates_small_manual_box_variations_and_preserves_reviews(self):
        a=[10,20,30,40];b=[11,19,32,42]
        folder,pitch,labels=self.duplicate_reviews([a,b,a])
        original=(folder/'labels.json').read_bytes()
        result=export_batch(self.root,self.root/'export')
        self.assertEqual(result['counts']['train'],1)
        self.assertEqual(result['duplicate_summary'],dict(reviewed_frames=3,unique_frames=1,duplicate_frames=2,compatible_box_duplicates=1))
        receipt=read_json(self.root/'export/pitch-export.json')['frames'][0]
        self.assertEqual(receipt['annotation']['boxes'],[a])
        self.assertEqual([r['annotation']['boxes'] for r in receipt['duplicates']],[[b],[a]])
        self.assertEqual([r['frame_number'] for r in receipt['duplicates']],[2,3])
        self.assertEqual([r['reason'] for r in receipt['duplicates']],['manual_box_jitter','identical_label'])
        self.assertEqual((folder/'labels.json').read_bytes(),original)
        repeat=export_batch(self.root,self.root/'repeat')
        self.assertEqual(read_json(self.root/'repeat/pitch-export.json')['frames'][0],receipt)
        self.assertEqual(repeat['duplicate_summary'],result['duplicate_summary'])

    def test_export_duplicate_policy_rejects_real_conflicts(self):
        cases=[([10,20,30,40],[None],'manual'),
               ([10,20,30,40],[[16,20,36,40]],'manual'),
               ([10,20,13,23],[[13,20,16,23]],'manual'),
               ([10,20,30,40],[[11,20,31,40]],'sam3'),
               ([10,20,30,40],[[7,20,27,40],[13,20,33,40]],'manual')]
        for i,(first,others,source) in enumerate(cases):
            with self.subTest(case=i):
                folder,pitch,labels=self.duplicate_reviews([first]+others,ident=f'case{i}')
                labels['frames'][-1]['source']=source
                atomic_json(folder/'labels.json',labels)
                with self.assertRaisesRegex(ValueError,rf'conflicting labels: pitch case{i} frame \d+ and pitch case{i} frame \d+'):
                    export_batch(self.root,self.root/f'export{i}')
                self.assertFalse((self.root/f'export{i}').exists())
                labels['review']='skipped';atomic_json(folder/'labels.json',labels)

    def test_export_duplicate_image_cannot_leak_between_sessions_and_splits(self):
        self.duplicate_reviews([[10,20,30,40]],ident='training',session='train-session')
        self.duplicate_reviews([[10,20,30,40]],ident='validation',session='val-session',split='valid')
        with self.assertRaisesRegex(ValueError,'Duplicate image crosses splits'):
            export_batch(self.root,self.root/'export')


if __name__=='__main__':unittest.main()
