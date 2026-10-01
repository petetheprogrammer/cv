"""Pinned public checkpoint selected by the user; convert only tensor data locally."""
import hashlib
from pathlib import Path
import shutil
import uuid
from project import atomic_json

REPOSITORY = '1038lab/sam3'
REVISION = 'ea8e153c669a0284a496c0ec65a53b8e4f5ca7e7'
SHA256 = '127037a7a11169c63a210b8e3e9caad24a66abdd65d3a78bbc3a7d8577d57026'
TOKENIZER_REVISION = '3d74acf9a28c67741b2f4f2ea7635f0aaf6f0268'


def download(folder, emit):
    from huggingface_hub import hf_hub_download
    from safetensors.torch import load_file
    import torch
    from transformers import CLIPTokenizerFast, Sam3Config, Sam3ImageProcessor, Sam3Model, Sam3Processor
    from sam3_conversion import convert_old_keys_to_new_keys, split_qkv
    folder = Path(folder).resolve()
    if folder.exists():
        raise ValueError('Choose a new model folder; existing models are preserved')
    emit(state='downloading', message='Downloading SAM 3 (3.45 GB) from 1038lab/sam3; download cache supports retry')
    checkpoint = Path(hf_hub_download(REPOSITORY, 'sam3.safetensors', revision=REVISION))
    with checkpoint.open('rb') as stream:
        actual = hashlib.file_digest(stream, 'sha256').hexdigest()
    if actual != SHA256:
        raise ValueError('The downloaded SAM 3 checkpoint hash does not match the pinned source')
    emit(state='converting', message='Preparing SAM 3 for local Windows inference')
    state = load_file(checkpoint, device='cpu')
    # Original combined checkpoints can prefix detector tensors. The video
    # tracker is unnecessary for independent training frames.
    if any(k.startswith('detector.') for k in state):
        state = {k[len('detector.'):]: v for k, v in state.items() if k.startswith('detector.')}
    mapping = convert_old_keys_to_new_keys(list(state))
    converted = {}
    for key, value in state.items():
        mapped = mapping[key]
        if mapped == 'vision_encoder.backbone.embeddings.position_embeddings':
            value = value[:, 1:, :]
        converted[mapped] = value
    del state
    converted = split_qkv(converted)
    if 'text_encoder.text_projection.weight' in converted:
        converted['text_encoder.text_projection.weight'] = converted['text_encoder.text_projection.weight'].T
    model = Sam3Model(Sam3Config())
    expected = model.state_dict()
    missing = sorted(set(expected) - set(converted))
    unused = sorted(set(converted) - set(expected))
    # Only known inference buffers/training heads may be absent from the image
    # implementation. Unknown omissions fail; never export random parameters.
    allowed_unused = [k for k in unused if 'rotary_emb.rope_embeddings' in k or
                      k.startswith(('inst_interactive_predictor.', 'tracker.', 'backbone.vision_backbone.sam2_convs.',
                                    'geometry_encoder.points_direct_project.', 'geometry_encoder.points_pool_project.',
                                    'geometry_encoder.points_pos_enc_project.'))]
    unexpected = sorted(set(unused) - set(allowed_unused))
    if missing or unexpected:
        raise ValueError(f'Checkpoint conversion mismatch: missing={missing[:20]}, unexpected={unexpected[:20]}')
    model.load_state_dict({k: converted[k] for k in expected}, strict=True)
    del converted
    staging = folder.with_name(folder.name + '.partial-' + uuid.uuid4().hex[:8])
    staging.mkdir(parents=True)
    model.save_pretrained(staging)
    tokenizer = CLIPTokenizerFast.from_pretrained('openai/clip-vit-base-patch32', revision=TOKENIZER_REVISION,
                                                  max_length=32, model_max_length=32)
    Sam3Processor(image_processor=Sam3ImageProcessor(), tokenizer=tokenizer).save_pretrained(staging)
    card = hf_hub_download(REPOSITORY, 'README.md', revision=REVISION)
    shutil.copyfile(card, staging / 'SOURCE_README.md')
    receipt = dict(repository=REPOSITORY, revision=REVISION, checkpoint_sha256=actual,
                   source_filename='sam3.safetensors', conversion='Transformers image detector, strict state dict',
                   source_converter_commit='22278df3198c4219f033f2a4b0931da3e5c21af4', unused_keys=unused,
                   tokenizer_repository='openai/clip-vit-base-patch32', tokenizer_revision=TOKENIZER_REVISION)
    with (staging / 'model.safetensors').open('rb') as stream:
        receipt['converted_sha256'] = hashlib.file_digest(stream, 'sha256').hexdigest()
    atomic_json(staging / 'apollo-download.json', receipt)
    staging.rename(folder)
    return receipt
