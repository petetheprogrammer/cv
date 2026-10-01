"""Prepare reviewed local team-detection ZIP additions; never train or change Apollo.

Only new staging directories are written. Exact identity checks are not proof of
different recordings. Color checks quarantine ambiguity; they never assign team
labels or certify annotation completeness. Rotation review uses exact image hashes.
"""
from collections import Counter, defaultdict
import hashlib
import json
import math
from pathlib import Path, PurePosixPath
import re
import shutil
import uuid
import zipfile

import cv2
import numpy as np
import yaml

from lineage import (digest, inspect_model, prepare_combination, read_inventory,
                     write_inventory, read_json, write_json, check_cancel)
from studio import import_dataset
from train import inspect_dataset


class PreparationError(ValueError):
    def __init__(self, message, audit):
        self.audit = str(audit)
        super().__init__(f'{message} Audit: {audit}')


def convert_box_row(line):
    """Return a valid AABB row with the original numeric class ID, or fail."""
    values = line.split()
    if len(values) not in (5, 9):
        raise ValueError('Expected five-field bounding boxes or nine-field OBB labels')
    cls = int(values[0])
    numbers = list(map(float, values[1:]))
    # Rotated-rectangle exports can put an edge at 1.0000000000000004.
    # Normalize floating-point noise only; genuinely out-of-frame boxes fail.
    if cls < 0 or not all(math.isfinite(n) and -1e-9 <= n <= 1+1e-9 for n in numbers):
        raise ValueError('Invalid class or nonfinite/out-of-bounds box coordinates')
    numbers = [min(1.0, max(0.0, n)) for n in numbers]
    if len(values) == 9:
        xs, ys = numbers[::2], numbers[1::2]
        x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
        numbers = [(x0+x1)/2, (y0+y1)/2, x1-x0, y1-y0]
    if numbers[2] <= 0 or numbers[3] <= 0:
        raise ValueError('Box has no positive area')
    return ' '.join([str(cls), *(format(n, '.12g') for n in numbers)]), len(values) == 9


def _converted_archive(source, destination, cancelled):
    """No filesystem extraction here; the resulting ZIP still uses studio's guards."""
    counts = Counter()
    with zipfile.ZipFile(source) as incoming:
        members = incoming.infolist()
        if len(members) > 200000 or sum(m.file_size for m in members) > 40*1024**3:
            raise ValueError('Dataset ZIP exceeds Apollo import size limits')
        with zipfile.ZipFile(destination, 'x', compression=zipfile.ZIP_STORED) as outgoing:
            for member in members:
                check_cancel(cancelled)
                # Preserve member identity and attributes so studio can reject
                # traversal, symlinks and conflicting duplicate entries normally.
                if member.is_dir():
                    outgoing.writestr(member, b'')
                    continue
                name = PurePosixPath(member.filename.replace('\\', '/'))
                if 'labels' in name.parts and name.suffix.lower() == '.txt':
                    if member.file_size > 1024*1024:
                        raise ValueError('An annotation file exceeds 1 MiB')
                    rows = []
                    for line in incoming.read(member).decode('utf-8-sig').splitlines():
                        if line.strip():
                            row, obb = convert_box_row(line)
                            counts['obb_boxes_converted' if obb else 'aabb_boxes'] += 1
                            rows.append(row)
                    outgoing.writestr(member, '\n'.join(rows)+('\n' if rows else ''))
                else:
                    with incoming.open(member) as left, outgoing.open(member, 'w') as right:
                        while chunk := left.read(1024*1024):
                            check_cancel(cancelled)
                            right.write(chunk)
    return dict(counts)


def _metadata_identity(metadata, readmes):
    urls=set(re.findall(r'https://universe\.roboflow\.com/([^/\s?#]+)/([^/\s?#]+)',readmes,re.I))
    versions=set(re.findall(r'(?m)^.+?\s+-\s+v(\d+)(?=\s|$)',readmes))
    declared = metadata.get('roboflow')
    if declared:
        if not isinstance(declared, dict) or any(k not in declared for k in ('workspace','project','version')):
            raise ValueError('Incomplete Roboflow source metadata')
        if not re.fullmatch(r'[1-9][0-9]*',str(declared['version'])):
            raise ValueError('Invalid Roboflow export version')
        if urls and urls!={(declared['workspace'],declared['project'])}:
            raise ValueError('README project contradicts YAML source metadata')
        if versions and versions!={str(int(declared['version']))}:
            raise ValueError('README export version contradicts YAML source metadata')
        return {'workspace':declared['workspace'],'project':declared['project'],'version':int(declared['version'])}
    if len(urls)!=1 or len(versions)!=1:
        raise ValueError('Cannot verify a unique Roboflow project and export version')
    # Roboflow OBB exports omit roboflow YAML metadata but include an export
    # title such as 'OW - v4 2025-...'. Require that exact version marker.
    workspace,project=next(iter(urls))
    return {'workspace':workspace,'project':project,'version':int(next(iter(versions)))}


def get_archive_identity(archive):
    """Read a ZIP's declared project/version; never infer identity from its filename."""
    with zipfile.ZipFile(archive) as source:
        entries=source.infolist()
        if len(entries)>200000 or sum(m.file_size for m in entries)>40*1024**3:
            raise ValueError('Dataset ZIP exceeds Apollo import size limits')
        yaml_entries=[m for m in entries if PurePosixPath(m.filename.replace('\\','/')).name in ('data.yaml','data.yml')]
        if not yaml_entries or any(m.file_size>1024*1024 for m in yaml_entries):
            raise ValueError('Expected a small dataset YAML')
        contents=[source.read(m) for m in yaml_entries]
        if any(payload!=contents[0] for payload in contents[1:]):
            raise ValueError('Conflicting dataset YAML files')
        metadata=yaml.safe_load(contents[0])
        if not isinstance(metadata,dict): raise ValueError('Expected dataset metadata')
        readme_entries=[m for m in entries if PurePosixPath(m.filename.replace('\\','/')).name.casefold().startswith('readme') and not m.is_dir()]
        if any(m.file_size>1024*1024 for m in readme_entries): raise ValueError('README exceeds 1 MiB')
        readmes='\n'.join(source.read(m).decode('utf-8-sig',errors='replace') for m in readme_entries)
        return _metadata_identity(metadata,readmes)


def verify_source(metadata, readmes, source):
    actual=_metadata_identity(metadata,readmes)
    if any(str(actual[k])!=str(source[k]) for k in ('workspace','project','version')):
        raise ValueError(f"Source metadata does not match {source['id']}")


def orientation_reason(source, readmes, image_sha):
    reviewed = source.get('reviewed_upright', [])
    if not isinstance(reviewed, list) or any(not isinstance(x, str) or not re.fullmatch(r'[0-9a-fA-F]{64}', x) for x in reviewed):
        raise ValueError('reviewed_upright must contain exact image SHA-256 values, never RF frame keys')
    if image_sha in {x.lower() for x in reviewed}:
        return None
    if source.get('orientation_policy') != 'upright-source':
        return 'orientation requires exact-image review'
    if not readmes.strip():
        return 'orientation metadata unavailable'
    lines = '\n'.join(line for line in readmes.splitlines() if 'auto-orientation' not in line.casefold())
    if re.search(r'\b(rotation|rotate|rotated|degrees?|shear|perspective)\b|flip[^\n]*vertical|vertical[^\n]*flip', lines, re.I):
        return 'source declares uncertain orientation augmentation'
    return None


def _color_masks(image):
    hsv = cv2.cvtColor(image, cv2.COLOR_BGR2HSV)
    h, s, v = cv2.split(hsv)
    strong = (s >= 100) & (v >= 115)
    # Default Overwatch friendly nameplates are cyan, frequently H=85..94,
    # whereas blue outlines/clothing extend farther around the hue wheel.
    return strong & ((h <= 10) | (h >= 174)), strong & (h >= 80) & (h <= 132)


def ignored_role(name):
    lower=name.casefold()
    if 'head' in lower: return 'head'
    if any(word in lower for word in ('name','plate','health','nick')): return 'nameplate'
    return 'unknown'


def color_quality(image, labels, ignored=()):
    """Conservative evidence around body edges/nameplates; never relabel boxes.

    Clear associated nameplates outrank clothing/projectile colors at body edges.
    Unknown/contradictory team evidence and orphan head labels are quarantined.
    Unexplained colors elsewhere are only warnings: architecture, effects and HUD
    cannot establish an unlabeled player. Passing does not certify completeness.
    """
    height, width = image.shape[:2]
    if not labels:
        return 'no labeled player bodies', {}
    red, blue = _color_masks(image)
    covered = np.zeros((height, width), np.uint8)
    bodies, evidence, warnings = [], [], []
    for cls, x, y, w, h in labels:
        x0, y0, x1, y1 = (x-w/2)*width, (y-h/2)*height, (x+w/2)*width, (y+h/2)*height
        if min(x0, y0) < 0 or x1 > width or y1 > height or w*width < 5 or h*height < 12:
            return 'clipped or too small body annotation', {'body': [x0,y0,x1,y1]}
        bodies.append((x0,y0,x1,y1))
    associated=defaultdict(list)
    for value in ignored:
        if isinstance(value,dict):
            row=value['box']; kind=value.get('kind','unknown')
        else:
            row=value
            # Compatibility for diagnostic callers predating named ignored
            # annotations. Production passes explicit class-name-derived kinds.
            kind='nameplate' if row[3]*width>=1.6*row[4]*height else 'head'
        if kind=='non_player': continue
        if kind=='excluded_player':
            return 'excluded player annotation present', {'class_name':value.get('class_name',''),'warnings':warnings}
        _,x,y,w,h=row; cx,cy=x*width,y*height
        if kind not in ('head','nameplate'):
            return 'ignored player annotation type is not reviewed', {'warnings':warnings}
        choices=[]
        for i,(x0,y0,x1,y1) in enumerate(bodies):
            bw,bh=x1-x0,y1-y0
            reach=1.6 if kind=='nameplate' else .7
            margin=.8*bw+3 if kind=='nameplate' else .5*bw+3
            if x0-margin<=cx<=x1+margin and y0-reach*bh<=cy<=y0+.40*bh:
                distance=((cx-(x0+x1)/2)/max(5,bw))**2+((cy-y0)/max(12,bh))**2
                choices.append((distance,i))
        if not choices:
            if kind=='head':
                return 'ignored player head has no labeled body', {'warnings':warnings}
            warnings.append('nameplate without associated visible body')
            continue
        _,best=min(choices)
        associated[best].append((kind,(max(0,int((x-w/2)*width)),max(0,int((y-h/2)*height)),
                                      min(width,int(math.ceil((x+w/2)*width))),min(height,int(math.ceil((y+h/2)*height))))))
    for i,((cls,*_),(x0,y0,x1,y1)) in enumerate(zip(labels,bodies)):
        bw, bh = x1-x0, y1-y0
        left, right = max(0,int(x0-.12*bw)), min(width,int(math.ceil(x1+.12*bw)))
        top, bottom = max(0,int(y0-.22*bh)), min(height,int(math.ceil(y1+.05*bh)))
        region = np.ones((bottom-top,right-left),bool)
        # Exclude the central clothing/weapon area; use perimeter and the area
        # above the body where outline/nameplate color is normally visible.
        ix0, ix1 = max(0,int(x0+.22*bw)-left), min(right-left,int(x1-.22*bw)-left)
        iy0, iy1 = max(0,int(y0+.20*bh)-top), min(bottom-top,int(y1-.12*bh)-top)
        if ix1>ix0 and iy1>iy0: region[iy0:iy1,ix0:ix1] = False
        counts = [int(np.count_nonzero(mask[top:bottom,left:right] & region)) for mask in (blue,red)]
        marker_counts=[0,0]; marker_area=0
        for kind,(a,b,c,d) in associated[i]:
            covered[b:d,a:c]=1
            if kind=='nameplate' and c>a and d>b:
                marker_area+=(c-a)*(d-b)
                for j,mask in enumerate((blue,red)): marker_counts[j]+=int(np.count_nonzero(mask[b:d,a:c]))
        needed=max(6,min(60,int(region.sum()*.003)))
        marker_min=max(3,min(16,int(marker_area*.012)))
        expected, contrary = counts[int(cls)], counts[1-int(cls)]
        marker_expected,marker_contrary=marker_counts[int(cls)],marker_counts[1-int(cls)]
        marker_agrees=marker_expected>=marker_min and marker_expected>=max(1,marker_contrary)*1.7
        marker_opposes=marker_contrary>=marker_min and marker_contrary>=max(1,marker_expected)*1.7
        evidence.append({'class': 'ally' if cls==0 else 'enemy', 'blue_pixels':counts[0],
                         'red_pixels':counts[1], 'minimum':needed,'nameplate_blue_pixels':marker_counts[0],
                         'nameplate_red_pixels':marker_counts[1],'nameplate_minimum':marker_min,
                         'evidence_source':'nameplate' if marker_agrees or marker_opposes else 'body perimeter'})
        if marker_opposes or (not marker_agrees and contrary>=needed and contrary>=expected*1.7):
            return 'strong team color contradicts label', {'boxes':evidence}
        if not marker_agrees and (expected<needed or expected<max(1,contrary)*2):
            return 'ambiguous team color', {'boxes':evidence}
        covered[top:bottom,left:right]=1
    outside = (red | blue) & ~covered.astype(bool)
    # Restrict this heuristic to the play area; HUD cannot prove an unlabeled player.
    outside[:int(height*.20)] = False
    outside[int(height*.90):] = False
    outside[:,:int(width*.05)] = False
    outside[:,int(width*.95):] = False
    n, _, stats, _ = cv2.connectedComponentsWithStats(outside.astype(np.uint8),8)
    outside_count=sum(int(area)>=24 and int(h)>=6 and int(w)>=2 for x,y,w,h,area in stats[1:])
    if outside_count: warnings.append('team-colored regions outside annotations: effects, scenery or unlabeled objects require review')
    return None, {'boxes':evidence,'warnings':warnings,'outside_color_regions':outside_count}


def identity_groups(records):
    roots = list(range(len(records)))
    def root(i):
        while roots[i] != i:
            roots[i] = roots[roots[i]]; i = roots[i]
        return i
    seen = {}
    for i,r in enumerate(records):
        keys = [('bytes',r['sha256']),('pixels',r['pixels_sha256'])]
        if r.get('roboflow_frame'): keys.append(('frame',r['roboflow_frame']))
        for key in keys:
            if key in seen: roots[root(i)] = root(seen[key])
            else: seen[key]=i
    groups=defaultdict(list)
    for i,r in enumerate(records): groups[root(i)].append(r)
    return list(groups.values())


def filter_groups(records, known):
    """Mark every leaked/conflicting group and retain one new identity per group."""
    retained=[]
    for group in identity_groups(records):
        reason = None
        if any(r['sha256'] in known['bytes'] or r['pixels_sha256'] in known['pixels'] or
               (r.get('roboflow_frame') and r['roboflow_frame'] in known['frames']) for r in group):
            reason='previously downloaded or exposed source identity'
        elif len({r['split'] for r in group})>1:
            reason='new identity group crosses splits'
        else:
            labels_by_pixels={}
            for r in group:
                label_key=json.dumps(sorted(r['labels']))
                if r['pixels_sha256'] in labels_by_pixels and labels_by_pixels[r['pixels_sha256']]!=label_key:
                    reason='identical pixels have conflicting labels'; break
                labels_by_pixels[r['pixels_sha256']]=label_key
        if reason:
            for r in group: r['reasons'].append(reason)
            continue
        eligible=[r for r in group if not r['reasons']]
        if eligible:
            winner=sorted(eligible,key=lambda r:(r['source'],r['sha256'],r['path']))[0]
            retained.append(winner)
            for r in eligible:
                if r is not winner: r['reasons'].append('duplicate new source identity')
    return retained


def resolve_source_split(source, relative_path, provider_split):
    """Apply explicit recording-level partition rules without trusting ZIP split names."""
    force=source.get('force_split')
    rules=source.get('split_overrides',[])
    allowed={'train','val','test'}
    if provider_split not in allowed or (force is not None and force not in allowed):
        raise ValueError('Split names must be train, val or test')
    if not isinstance(rules,list) or (force is not None and rules):
        raise ValueError('Use force_split or split_overrides, not both')
    compiled=[]
    for rule in rules:
        if not isinstance(rule,dict) or set(rule)!={'pattern','split'} or rule['split'] not in allowed:
            raise ValueError('Each split override needs only pattern and a valid split')
        pattern=rule['pattern']
        if not isinstance(pattern,str) or not 1<=len(pattern)<=512:
            raise ValueError('Split override patterns must be nonempty regex strings up to 512 characters')
        try: compiled.append((re.compile(pattern),rule['split']))
        except re.error as error: raise ValueError('Invalid split override regex: '+str(error)) from error
    normalized=str(relative_path).replace('\\','/')
    matched=[split for pattern,split in compiled if pattern.search(normalized)]
    if len(matched)>1:
        raise ValueError('Multiple split override rules match '+normalized)
    return force or (matched[0] if matched else provider_split)


def excluded_image_hashes(source):
    values=source.get('excluded_images',[])
    if not isinstance(values,list) or any(not isinstance(value,str) or not re.fullmatch(r'[0-9a-fA-F]{64}',value) for value in values):
        raise ValueError('excluded_images must contain exact image SHA-256 values')
    return {value.lower() for value in values}


def prepare_additions(config, archives, workdir, progress=lambda value:None, cancelled=lambda:False):
    """Return combined data/report plus new-versus-replay audit counts.

    Config: parent_manifest; downloaded_index:{path,sha256}; sources:[{id,
    workspace,project,version,class_map,orientation_policy,reviewed_upright?,
    ignored_class_roles?:{ignored_name:player_part|non_player|excluded_player},
    split_overrides?:[{pattern,split}],force_split?,excluded_images?:[sha256]}];
    min_new_images=100; min_new_boxes_per_class=20. Archives maps IDs to ZIPs.
    reviewed_upright accepts only exact image SHA256. No callbacks execute source YAML.
    """
    root=Path(workdir).resolve()/('prepare-'+uuid.uuid4().hex)
    root.mkdir(parents=True,exist_ok=False)
    audit_path=root/'batch-audit.json'; rows_path=root/'batch-audit.jsonl'
    audit={'schema':'apollo.batch-data-audit/1','state':'preparing','sources':[],
           'limitations':['Exact identity checks do not establish independent recordings.',
                         'Color heuristics never assign labels and cannot certify complete annotations.',
                         'Unreviewed rotated images are quarantined; source-frame keys cannot approve rotation variants.']}
    records=[]
    cv2.setNumThreads(2)
    def save():
        audit['input_images']=len(records)
        audit['quarantined_images']=sum(bool(r['reasons']) for r in records)
        audit['reasons']=dict(Counter(reason for r in records for reason in r['reasons']))
        write_inventory(rows_path,records)
        audit['audit_records']=str(rows_path); audit['audit_records_sha256']=digest(rows_path)
        write_json(audit_path,audit)
    try:
        check_cancel(cancelled)
        minimum=int(config.get('min_new_images',100)); box_min=int(config.get('min_new_boxes_per_class',20))
        if minimum<1 or box_min<1: raise ValueError('New-data thresholds must be positive')
        sources=config['sources']
        ids=[s['id'] for s in sources]
        if not sources or len(set(ids))!=len(ids) or any(not re.fullmatch(r'[A-Za-z0-9_-]{1,80}',x) for x in ids):
            raise ValueError('Source IDs must be unique safe names')
        if set(archives)!=set(ids): raise ValueError('Every configured source must have exactly one ZIP')
        parent=inspect_model(config['parent_manifest'],cancelled)
        if parent['history']!='verified' or parent['classes']!=['ally','enemy'] or not parent.get('original'):
            raise ValueError('An unchanged verified ally/enemy parent and its original data are required')
        for key in ('inventory','exposure'):
            if not parent.get(key) or digest(parent[key])!=parent[key+'_sha256']:
                raise ValueError('Parent '+key+' is missing or changed')
        downloaded=config['downloaded_index']
        if digest(downloaded['path'])!=downloaded['sha256']:
            raise ValueError('Downloaded image index changed')
        known={'bytes':set(),'pixels':set(),'frames':set()}
        for path in (downloaded['path'],parent['exposure']):
            for r in read_inventory(path):
                known['bytes'].add(r['sha256']); known['pixels'].add(r['pixels_sha256'])
                if r.get('roboflow_frame'): known['frames'].add(r['roboflow_frame'])
        audit['parent']={k:parent[k] for k in ('checkpoint','sha256','classes','inventory_sha256','exposure_sha256')}
        audit['original_replay_by_split']=parent['images']; audit['original_replay_images']=sum(parent['images'].values())
        audit['downloaded_index']=dict(downloaded)
        for source in sources:
            check_cancel(cancelled)
            progress('Importing and checking '+source['id'])
            original=Path(archives[source['id']]).resolve(strict=True)
            source_sha=digest(original)
            if source.get('sha256') and source['sha256']!=source_sha: raise ValueError('Source ZIP hash changed')
            source_audit={'id':source['id'],'source':str(original),'sha256':source_sha,'state':'importing'}
            audit['sources'].append(source_audit)
            converted=root/(source['id']+'-bounding-boxes.zip')
            conversion=_converted_archive(original,converted,cancelled)
            imported=import_dataset(converted,root/'imported',cancelled)
            data=Path(imported['data']); clean,names,counts,metadata=inspect_dataset(data,cancelled)
            source_audit.update(imported=str(data),metadata=metadata,conversion=conversion)
            readmes='\n'.join(p.read_text(encoding='utf-8-sig',errors='replace') for p in data.parent.glob('README*') if p.is_file())
            verify_source(metadata,readmes,source)
            class_map=source['class_map']
            if set(class_map)!=set(names) or any(v not in ('ally','enemy',None) for v in class_map.values()):
                raise ValueError(f"Exact class map for {source['id']} does not cover supported source classes: {names}")
            roles=source.get('ignored_class_roles',{})
            if not isinstance(roles,dict) or not set(roles).issubset({name for name,target in class_map.items() if target is None}) or any(
                    role not in ('player_part','non_player','excluded_player') for role in roles.values()):
                raise ValueError('Ignored class roles must describe only declared ignored names with supported roles')
            resolve_source_split(source,'__policy_validation__','train')
            excluded_hashes=excluded_image_hashes(source)
            # Validate review policy even if the source has no usable boxes.
            orientation_reason(source,readmes,'0'*64)
            source_audit.update(class_map=class_map,ignored_class_roles=roles,orientation_policy=source.get('orientation_policy'),
                                reviewed_upright_count=len(source.get('reviewed_upright',[])),
                                force_split=source.get('force_split'),split_overrides=source.get('split_overrides',[]),
                                excluded_images=sorted(excluded_hashes))
            for split in ('train','val','test'):
                if split not in clean: continue
                for path in sorted(Path(clean[split]).iterdir()):
                    if path.suffix.lower() not in ('.jpg','.jpeg','.png'): continue
                    check_cancel(cancelled)
                    encoded=path.read_bytes(); sha=hashlib.sha256(encoded).hexdigest()
                    image=cv2.imdecode(np.frombuffer(encoded,np.uint8),cv2.IMREAD_COLOR)
                    if image is None: raise ValueError('Cannot decode '+str(path))
                    labels=[]; ignored=[]
                    label=path.parent.parent/'labels'/(path.stem+'.txt')
                    for line in label.read_text(encoding='utf-8-sig').splitlines():
                        if not line.strip(): continue
                        values=line.split(); old=int(values[0]); coords=list(map(float,values[1:]))
                        target=class_map[names[old]]
                        if target is None:
                            role=roles.get(names[old],'player_part')
                            ignored.append({'box':[old,*coords],'class_name':names[old],
                                            'kind':ignored_role(names[old]) if role=='player_part' else role})
                        else: labels.append([0 if target=='ally' else 1,*coords])
                    labels=sorted([list(row) for row in {tuple(row) for row in labels}])
                    reasons=[]
                    if sha in excluded_hashes: reasons.append('exact image excluded after visual review')
                    orientation=orientation_reason(source,readmes,sha)
                    if orientation: reasons.append(orientation)
                    color,detail=color_quality(image,labels,ignored)
                    if color: reasons.append(color)
                    actual_split=resolve_source_split(source,path.relative_to(data.parent),split)
                    records.append({'source':source['id'],'source_split':split,'split':actual_split,'path':str(path),'sha256':sha,
                        'pixels_sha256':hashlib.sha256(str(image.shape).encode()+image.tobytes()).hexdigest(),
                        'roboflow_frame':path.stem.split('.rf.')[0].casefold() if '.rf.' in path.stem else '',
                        'labels':labels,'ignored_boxes':len(ignored),'reasons':reasons,'color_evidence':detail})
                    if len(records)%100==0: progress(f"Reviewed {len(records)} candidate images")
            if digest(original)!=source_sha: raise ValueError('Source ZIP changed during preparation')
            source_audit['state']='reviewed'
        retained=filter_groups(records,known)
        new_splits=dict(Counter(r['split'] for r in retained))
        new_boxes=Counter('ally' if row[0]==0 else 'enemy' for r in retained for row in r['labels'])
        train_boxes=Counter(row[0] for r in retained if r['split']=='train' for row in r['labels'])
        for source in audit['sources']:
            own=[r for r in records if r['source']==source['id']]
            source.update(input_images=len(own),accepted_images=sum(not r['reasons'] for r in own),
                          provider_splits=dict(Counter(r['source_split'] for r in own)),
                          assigned_splits=dict(Counter(r['split'] for r in own)),
                          quarantine_reasons=dict(Counter(reason for r in own for reason in r['reasons'])))
        audit.update(new_images=len(retained),new_images_by_split=new_splits,new_boxes_by_class=dict(new_boxes),
                     thresholds={'min_new_images':minimum,'min_new_boxes_per_class':box_min})
        save()
        if len(retained)<minimum or any(new_boxes[c]<box_min for c in ('ally','enemy')):
            raise ValueError('Too few verified new images or ally/enemy boxes after quarantine')
        if not new_splits.get('train') or not new_splits.get('val') or not train_boxes[0] or not train_boxes[1]:
            raise ValueError('New data needs separate train/validation frames and both teams in training')
        staged=root/'new-data'
        for split in new_splits:
            (staged/split/'images').mkdir(parents=True); (staged/split/'labels').mkdir()
        for r in retained:
            check_cancel(cancelled)
            source=Path(r['path']); destination=staged/r['split']/'images'/source.name
            if destination.exists(): raise ValueError('Different source images have colliding file names')
            shutil.copyfile(source,destination)
            if digest(destination)!=r['sha256']: raise ValueError('Image changed during copying')
            label=destination.parent.parent/'labels'/(destination.stem+'.txt')
            label.write_text(''.join(' '.join(map(str,row))+'\n' for row in r['labels']),encoding='utf-8')
        metadata={'names':['ally','enemy'],'nc':2,'train':'train/images','val':'val/images',
                  'apollo_name':'Reviewed new red-enemy blue-ally additions',
                  'apollo_sources':[{k:s[k] for k in ('workspace','project','version')} for s in sources]}
        if new_splits.get('test'): metadata['test']='test/images'
        (staged/'data.yaml').write_text(yaml.safe_dump(metadata,sort_keys=False),encoding='utf-8')
        progress('Combining new data with unchanged original ally/enemy replay')
        result=prepare_combination({'parent':parent,'sources':[
            {'data':parent['original']['data'],'role':'original'}, {'data':str(staged/'data.yaml'),'role':'added'}]},
            root/'combined',cancelled,progress)
        combined=read_inventory(Path(result['report']).parent/'dataset-inventory.jsonl')
        replay=Counter(r['split'] for r in combined if r.get('source')==0)
        added=Counter(r['split'] for r in combined if r.get('source')==1)
        if dict(replay)!=parent['images'] or sum(added.values())!=len(retained):
            raise ValueError('Combination removed unexpected original replay or reviewed new images')
        audit.update(state='prepared',data=result['data'],report=result['report'])
        save()
        report=read_json(result['report']); report['batch_audit']=str(audit_path)
        report['batch_audit_sha256']=digest(audit_path); write_json(result['report'],report)
        return {**result,'audit':str(audit_path),'audit_records':str(rows_path),
                'parent_checkpoint':parent['checkpoint'],'parent_sha256':parent['sha256'],
                'classes':['ally','enemy'],'target_classes':['enemy'],'new_images':len(retained),
                'new_boxes_by_class':dict(new_boxes),'new_images_by_split':new_splits,
                'original_replay_images':sum(replay.values()),'original_replay_by_split':dict(replay),
                'sources':audit['sources']}
    except Exception as error:
        audit.update(state='cancelled' if isinstance(error,InterruptedError) else 'error',message=str(error))
        save()
        if isinstance(error,InterruptedError): raise
        raise PreparationError(str(error),audit_path) from error
