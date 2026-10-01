"""Batch preparation safety/lineage tests using synthetic images, never training."""
import copy
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

import cv2
import numpy as np
import yaml

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'tools/aim'))
import batch_data as batch
import lineage


LABELS=[[0,.28,.52,.18,.55],[1,.70,.52,.18,.55]]


def scene(index=1,swap=False):
    image=np.full((120,160,3),35,np.uint8)
    image[2:5,2:5]=index
    for cls,x,y,w,h in LABELS:
        color=(255,0,0) if (cls==0)^swap else (0,0,255)
        p0=(round((x-w/2)*160),round((y-h/2)*120))
        p1=(round((x+w/2)*160),round((y+h/2)*120))
        cv2.rectangle(image,p0,p1,color,2)
    return image


def record(name,split='train',pixels=None,frame='',reasons=None,labels=None):
    return dict(source='fixture',path=name,sha256=name,pixels_sha256=pixels or name,
                roboflow_frame=frame,split=split,reasons=reasons or [],labels=labels or LABELS)


class BatchDataTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(); self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)
        self.source=dict(id='new',workspace='fixture',project='new-ow',version=4,
                         class_map={'Friendly':'ally','Enemy':'enemy'},orientation_policy='upright-source')

    def archive(self,name='source.zip',obb=False,rotation=False,readme_identity=False,indices=None,extra_class=None):
        path=self.root/name
        with zipfile.ZipFile(path,'w') as archive:
            metadata={'names':['Friendly','Enemy'],'train':'train/images','val':'valid/images','test':'test/images',
                      'download':'UNTRUSTED_HOOK_MUST_NEVER_RUN'}
            if extra_class: metadata['names'].append(extra_class)
            if not readme_identity:
                metadata['roboflow']={k:self.source[k] for k in ('workspace','project','version')}
            archive.writestr('data.yaml',yaml.safe_dump(metadata))
            archive.writestr('README.dataset.txt','https://universe.roboflow.com/fixture/new-ow\n')
            archive.writestr('README.roboflow.txt','OW models - v4 2026-01-01\n'+
                             ('* Random rotation of -15 to +15 degrees\n' if rotation else 'No image augmentation techniques were applied.\n'))
            for i,split in enumerate(('train','train','valid','test')):
                marker=indices[i] if indices else 10+i
                image=scene(marker)
                ok,encoded=cv2.imencode('.png',image); self.assertTrue(ok)
                stem=f'new-{marker}.rf.{i:04}'
                archive.writestr(f'{split}/images/{stem}.png',encoded.tobytes())
                rows=[]
                for cls,x,y,w,h in LABELS:
                    coords=[x-w/2,y-h/2,x+w/2,y-h/2,x+w/2,y+h/2,x-w/2,y+h/2] if obb else [x,y,w,h]
                    rows.append(' '.join(map(str,[cls,*coords])))
                if extra_class: rows.append('2 .5 .08 .8 .08')
                archive.writestr(f'{split}/labels/{stem}.txt','\n'.join(rows)+'\n')
        return path

    def parent(self):
        data=self.root/'original'; data.mkdir()
        for i,split in enumerate(('train','val','test')):
            images=data/split/'images'; images.mkdir(parents=True)
            labels=data/split/'labels'; labels.mkdir()
            cv2.imwrite(str(images/f'parent-{i}.rf.original.png'),scene(100+i))
            (labels/f'parent-{i}.rf.original.txt').write_text(''.join(' '.join(map(str,row))+'\n' for row in LABELS))
        (data/'data.yaml').write_text(yaml.safe_dump({'names':['ally','enemy'],'train':'train/images','val':'val/images','test':'test/images'}))
        run=self.root/'parent-run'; weights=run/'training/weights'; weights.mkdir(parents=True)
        checkpoint=weights/'best.pt'; checkpoint.write_bytes(b'unit fixture: never load this as a checkpoint')
        samples=lineage.inventory_dataset(data/'data.yaml')
        inv=lineage.write_inventory(run/'dataset-inventory.jsonl',samples)
        exp=lineage.write_inventory(run/'training-exposure.jsonl',samples)
        receipt={'model_name':'parent-fixture','dataset':str(data/'data.yaml'),'classes':['ally','enemy'],
                 'target_classes':['enemy'],'images':{'train':1,'val':1,'test':1},
                 'checkpoint_hashes':{'best.pt':lineage.digest(checkpoint)},
                 'model_data':{'version':1,'inventory_sha256':inv,'exposure_sha256':exp}}
        (run/'training-receipt.json').write_text(json.dumps(receipt))
        manifest=run/'model.json'; manifest.write_text('{}')
        index=self.root/'downloaded.jsonl'; index.write_text('')
        return dict(parent_manifest=str(manifest),downloaded_index={'path':str(index),'sha256':lineage.digest(index)},
                    sources=[copy.deepcopy(self.source)],min_new_images=2,min_new_boxes_per_class=1)

    def test_obb_conversion_and_invalid_coordinates(self):
        row,obb=batch.convert_box_row('1 .2 .1 .8 .1 .8 .9 .2 .9')
        self.assertTrue(obb); self.assertEqual(row,'1 0.5 0.5 0.6 0.8')
        for bad in ('1 .5 .5 0 .5','0 nan .5 .5 .5','1 0 0 1 0 1 2 0 1','-1 .5 .5 .5 .5','1 .1 .2'):
            with self.assertRaises(ValueError): batch.convert_box_row(bad)
        actual='1 0.89765625 0.1462962962962965 0.526171875 0.14629629629629645 0.526171875 1.0000000000000002 0.89765625 1.0000000000000004'
        row,obb=batch.convert_box_row(actual)
        self.assertTrue(obb)
        self.assertTrue(all(0<=float(value)<=1 for value in row.split()[1:]))
        with self.assertRaises(ValueError): batch.convert_box_row(actual.replace('1.0000000000000004','1.01'))

    def test_identity_metadata_and_obb_readme_fallback_ignore_filename(self):
        for fallback in (False,True):
            archive=self.archive(f'arbitrary-title-{fallback}.zip',obb=True,readme_identity=fallback)
            self.assertEqual(batch.get_archive_identity(archive),{'workspace':'fixture','project':'new-ow','version':4})
        with self.assertRaisesRegex(ValueError,'does not match'):
            batch.verify_source({'roboflow':{'workspace':'fixture','project':'new-ow','version':7}},'',self.source)
        with self.assertRaisesRegex(ValueError,'unique'):
            batch.verify_source({},'a downloaded filename v4',self.source)
        metadata={'roboflow':{'workspace':'fixture','project':'new-ow','version':4}}
        with self.assertRaisesRegex(ValueError,'version contradicts'):
            batch.verify_source(metadata,'OW - v7 2026\nhttps://universe.roboflow.com/fixture/new-ow\n',self.source)
        with self.assertRaisesRegex(ValueError,'project contradicts'):
            batch.verify_source(metadata,'OW - v4 2026\nhttps://universe.roboflow.com/other/new-ow\n',self.source)

    def test_rotation_requires_exact_image_review_not_shared_rf_key(self):
        sha='a'*64
        self.assertIn('uncertain',batch.orientation_reason(self.source,'Rotate 90 degrees',sha))
        reviewed={**self.source,'reviewed_upright':[sha]}
        self.assertIsNone(batch.orientation_reason(reviewed,'Rotate 90 degrees',sha))
        self.assertIn('uncertain',batch.orientation_reason(reviewed,'Rotate 90 degrees','b'*64))
        with self.assertRaisesRegex(ValueError,'never RF'):
            batch.orientation_reason({**self.source,'reviewed_upright':['frame_012']},'Rotate 90 degrees',sha)
        self.assertIsNone(batch.orientation_reason(self.source,'Auto-orientation of pixel data\nNo image augmentation',sha))
        self.assertIn('unavailable',batch.orientation_reason(self.source,'',sha))

    def test_color_checks_do_not_relabel_and_reject_unexplained_players(self):
        original=copy.deepcopy(LABELS)
        self.assertIsNone(batch.color_quality(scene(),LABELS)[0])
        self.assertIn('contradicts',batch.color_quality(scene(swap=True),LABELS)[0])
        self.assertIn('ambiguous',batch.color_quality(np.full((120,160,3),35,np.uint8),LABELS)[0])
        self.assertIn('no labeled body',batch.color_quality(scene(),LABELS,[[3,.5,.5,.08,.1]])[0])
        extra=scene(); cv2.rectangle(extra,(77,49),(82,70),(0,0,255),-1)
        reason,detail=batch.color_quality(extra,LABELS)
        self.assertIsNone(reason)
        self.assertGreater(detail['outside_color_regions'],0)
        self.assertTrue(detail['warnings'])
        self.assertEqual(LABELS,original)

    def test_associated_cyan_nameplate_outweighs_clothing_but_wrong_team_is_rejected(self):
        image=scene()
        image[np.all(image==[255,0,0],axis=2)]=[0,0,255]  # Red clothing/effect on the labeled ally.
        cv2.rectangle(image,(34,18),(56,21),(255,255,0),-1)  # H=90 cyan, above the body box.
        plate={'box':[5,.28125,.1625,.14375,.0333333],'kind':'nameplate','class_name':'NameT'}
        reason,detail=batch.color_quality(image,LABELS,[plate])
        self.assertIsNone(reason)
        self.assertEqual(detail['boxes'][0]['evidence_source'],'nameplate')
        image=scene(); cv2.rectangle(image,(34,18),(56,21),(0,0,255),-1)
        self.assertIn('contradicts',batch.color_quality(image,LABELS,[plate])[0])
        self.assertEqual(batch.ignored_role('FriendlyNick'),'nameplate')

    def test_ignored_ui_does_not_require_body_but_excluded_player_quarantines(self):
        ui={'box':[7,.5,.08,.8,.08],'kind':'non_player','class_name':'objective-marker'}
        self.assertIsNone(batch.color_quality(scene(),LABELS,[ui])[0])
        dead={**ui,'kind':'excluded_player','class_name':'dead-friendly'}
        self.assertIn('excluded player',batch.color_quality(scene(),LABELS,[dead])[0])
        unknown={**ui,'kind':'unknown'}
        self.assertIn('not reviewed',batch.color_quality(scene(),LABELS,[unknown])[0])

    def test_configured_nonplayer_and_excluded_player_roles_apply_during_preparation(self):
        config=self.parent(); source=self.archive(extra_class='objective-or-player')
        config['sources'][0]['class_map']['objective-or-player']=None
        config['sources'][0]['ignored_class_roles']={'objective-or-player':'non_player'}
        result=batch.prepare_additions(config,{'new':source},self.root/'work-ui')
        self.assertEqual(result['new_images'],4)
        self.assertEqual(result['new_boxes_by_class'],{'ally':4,'enemy':4})
        config['sources'][0]['ignored_class_roles']['objective-or-player']='excluded_player'
        with self.assertRaises(batch.PreparationError) as caught:
            batch.prepare_additions(config,{'new':source},self.root/'work-player')
        audit=lineage.read_json(caught.exception.audit)
        self.assertEqual(audit['reasons']['excluded player annotation present'],4)

    def test_cross_split_transitive_groups_and_known_variants_are_all_excluded(self):
        rows=[record('a','train','same','one'),record('b','train','same','two'),record('c','val','other','two')]
        known={'bytes':set(),'pixels':set(),'frames':set()}
        self.assertEqual(batch.filter_groups(rows,known),[])
        self.assertTrue(all('new identity group crosses splits' in r['reasons'] for r in rows))
        rows=[record('x',frame='old'),record('y',frame='old')]
        known['frames'].add('old')
        self.assertEqual(batch.filter_groups(rows,known),[])
        self.assertTrue(all('previously downloaded or exposed source identity' in r['reasons'] for r in rows))

    def test_same_split_duplicates_keep_one_and_conflicting_labels_keep_none(self):
        known={'bytes':set(),'pixels':set(),'frames':set()}
        rows=[record('a',pixels='same'),record('b',pixels='same')]
        self.assertEqual(len(batch.filter_groups(rows,known)),1)
        self.assertEqual(sum(bool(r['reasons']) for r in rows),1)
        rows=[record('a',pixels='same'),record('b',pixels='same',labels=[[1,.5,.5,.3,.4]])]
        self.assertEqual(batch.filter_groups(rows,known),[])
        self.assertTrue(all('identical pixels have conflicting labels' in r['reasons'] for r in rows))

    def test_recording_split_rules_and_ambiguity_fail_closed(self):
        source={'split_overrides':[{'pattern':'recording-one_','split':'train'}, {'pattern':'recording-two_','split':'val'}]}
        for provider in ('train','val','test'):
            self.assertEqual(batch.resolve_source_split(source,provider+'/images/recording-one_123.jpg',provider),'train')
            self.assertEqual(batch.resolve_source_split(source,provider+'/images/recording-two_456.jpg',provider),'val')
        self.assertEqual(batch.resolve_source_split({'force_split':'train'},'test/images/a.jpg','test'),'train')
        for bad in ({'force_split':'train','split_overrides':[{'pattern':'.*','split':'train'}]},
                    {'split_overrides':[{'pattern':'.*','split':'train'},{'pattern':'images','split':'train'}]},
                    {'split_overrides':[{'pattern':'[','split':'train'}]}, {'force_split':'valid'}):
            with self.assertRaises(ValueError): batch.resolve_source_split(bad,'test/images/a.jpg','test')

    def test_split_override_retains_source_split_and_prevents_false_crosssplit_exclusion(self):
        config=self.parent(); source=self.archive(indices=[10,11,11,13])
        config['sources'][0]['split_overrides']=[{'pattern':'new-11[.]rf[.]','split':'train'},
                                              {'pattern':'new-13[.]rf[.]','split':'val'}]
        result=batch.prepare_additions(config,{'new':source},self.root/'work')
        self.assertEqual(result['new_images'],3)
        self.assertEqual(result['new_images_by_split'],{'train':2,'val':1})
        rows=lineage.read_inventory(result['audit_records'])
        moved=[r for r in rows if 'new-11.rf' in r['path']]
        self.assertEqual({r['source_split'] for r in moved},{'train','val'})
        self.assertEqual({r['split'] for r in moved},{'train'})
        self.assertTrue(any('duplicate new source identity' in r['reasons'] for r in moved))
        self.assertFalse(any('new identity group crosses splits' in r['reasons'] for r in moved))

    def test_exact_image_exclusion_is_recorded_without_changing_original(self):
        config=self.parent(); source=self.archive()
        with zipfile.ZipFile(source) as archive:
            name=next(n for n in archive.namelist() if n.startswith('test/images/'))
            excluded=hashlib.sha256(archive.read(name)).hexdigest()
        config['sources'][0]['excluded_images']=[excluded]
        before=lineage.digest(source)
        result=batch.prepare_additions(config,{'new':source},self.root/'work')
        self.assertEqual(result['new_images'],3)
        row=next(r for r in lineage.read_inventory(result['audit_records']) if r['sha256']==excluded)
        self.assertIn('exact image excluded after visual review',row['reasons'])
        self.assertEqual(lineage.digest(source),before)
        with self.assertRaises(ValueError): batch.excluded_image_hashes({'excluded_images':['frame-name']})

    def test_preparation_preserves_originals_and_reports_new_vs_replay(self):
        config=self.parent(); source=self.archive(obb=True,readme_identity=True)
        before={str(p):lineage.digest(p) for p in (self.root/'original').rglob('*') if p.is_file()}
        source_sha=lineage.digest(source)
        result=batch.prepare_additions(config,{'new':source},self.root/'work')
        self.assertEqual(result['new_images'],4)
        self.assertEqual(result['new_boxes_by_class'],{'ally':4,'enemy':4})
        self.assertEqual(result['original_replay_images'],3)
        self.assertEqual(result['target_classes'],['enemy'])
        self.assertEqual(lineage.inspect_dataset(result['data'])[2],{'train':3,'val':2,'test':2})
        self.assertEqual(lineage.digest(source),source_sha)
        self.assertEqual(before,{str(p):lineage.digest(p) for p in (self.root/'original').rglob('*') if p.is_file()})
        report=lineage.read_json(result['report'])
        self.assertEqual(report['batch_audit_sha256'],lineage.digest(result['audit']))
        self.assertEqual(lineage.read_json(result['audit'])['state'],'prepared')
        self.assertEqual(result['sources'][0]['conversion']['obb_boxes_converted'],8)
        self.assertNotIn('UNTRUSTED_HOOK',Path(result['data']).read_text())

    def test_threshold_failure_persists_quarantine_with_originals_unchanged(self):
        config=self.parent(); source=self.archive(rotation=True)
        before=lineage.digest(source)
        with self.assertRaises(batch.PreparationError) as caught:
            batch.prepare_additions(config,{'new':source},self.root/'work')
        audit=lineage.read_json(caught.exception.audit)
        self.assertEqual(audit['state'],'error'); self.assertEqual(audit['new_images'],0)
        self.assertEqual(audit['quarantined_images'],4)
        self.assertEqual(audit['reasons']['source declares uncertain orientation augmentation'],4)
        self.assertEqual(lineage.digest(source),before)
        self.assertTrue(Path(audit['audit_records']).is_file())

    def test_exact_allowlist_approves_only_reviewed_rotation_variants(self):
        config=self.parent(); source=self.archive(rotation=True)
        with zipfile.ZipFile(source) as archive:
            names=[n for n in archive.namelist() if '/images/' in n]
            approved=[hashlib.sha256(archive.read(n)).hexdigest() for n in names if n.startswith(('train/','valid/'))]
        config['sources'][0]['reviewed_upright']=approved
        result=batch.prepare_additions(config,{'new':source},self.root/'work')
        self.assertEqual(result['new_images'],3)
        self.assertEqual(lineage.read_json(result['audit'])['quarantined_images'],1)

    def test_tampered_index_unknown_class_wrong_version_and_traversal_fail_closed(self):
        config=self.parent(); source=self.archive()
        for change in ('index','class','version','ignored_role'):
            modified=copy.deepcopy(config)
            if change=='index': modified['downloaded_index']['sha256']='0'*64
            if change=='class': del modified['sources'][0]['class_map']['Enemy']
            if change=='version': modified['sources'][0]['version']=5
            if change=='ignored_role': modified['sources'][0]['ignored_class_roles']={'Enemy':'non_player'}
            with self.assertRaises(batch.PreparationError):
                batch.prepare_additions(modified,{'new':source},self.root/('work-'+change))
        unsafe=self.archive('unsafe.zip')
        with zipfile.ZipFile(unsafe,'a') as archive: archive.writestr('../outside.txt','must not be extracted')
        with self.assertRaisesRegex(batch.PreparationError,'unsafe file path'):
            batch.prepare_additions(config,{'new':unsafe},self.root/'work-unsafe')
        self.assertFalse((self.root/'outside.txt').exists())

    def test_cancellation_persists_state_without_import_or_training(self):
        config=self.parent(); source=self.archive()
        with self.assertRaises(InterruptedError):
            batch.prepare_additions(config,{'new':source},self.root/'work',cancelled=lambda:True)
        audits=list((self.root/'work').glob('*/batch-audit.json'))
        self.assertEqual(len(audits),1)
        self.assertEqual(lineage.read_json(audits[0])['state'],'cancelled')


if __name__=='__main__':
    unittest.main()
