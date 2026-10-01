"""Official Transformers SAM 3 adapter. Weights load locally, never remote code."""
import hashlib
import json
from pathlib import Path
from types import SimpleNamespace


def model_identity(folder):
    folder = Path(folder).resolve(strict=True)
    if not (folder / 'config.json').is_file() or not list(folder.glob('*.safetensors')):
        raise RuntimeError('SAM 3 model files are missing. Use Download SAM 3 in Dataset Studio or choose an existing converted model folder.')
    config = json.loads((folder / 'config.json').read_text())
    if config.get('model_type') != 'sam3':
        raise ValueError('Choose the Hugging Face SAM 3 image model folder')
    receipt = folder / 'apollo-download.json'
    metadata = json.loads(receipt.read_text()) if receipt.exists() else {}
    return {'path': str(folder), 'revision': metadata.get('revision'), 'weights_sha256': metadata.get('converted_sha256'),
            'config_sha256': hashlib.sha256((folder / 'config.json').read_bytes()).hexdigest()}


class Sam3Annotator:
    def __init__(self, folder, emit):
        import torch
        from transformers import Sam3Model, Sam3Processor
        self.identity = model_identity(folder)
        if not torch.cuda.is_available():
            raise RuntimeError('CUDA is unavailable in the annotation environment')
        free, total = torch.cuda.mem_get_info()
        if free < 4 * 1024**3:
            raise RuntimeError('Free GPU memory is below 4 GB. Stop live vision or training, then retry annotation.')
        emit(state='loading', message=f'Loading SAM 3 on {torch.cuda.get_device_name(0)}')
        self.torch = torch
        self.dtype = torch.bfloat16 if torch.cuda.is_bf16_supported() else torch.float16
        self.processor = Sam3Processor.from_pretrained(folder, local_files_only=True)
        if self.identity.get('weights_sha256'):
            with (Path(folder) / 'model.safetensors').open('rb') as stream:
                actual = hashlib.file_digest(stream, 'sha256').hexdigest()
            if actual != self.identity['weights_sha256']:
                raise ValueError('SAM 3 weights changed since conversion; restore the verified model')
        self.model, info = Sam3Model.from_pretrained(folder, local_files_only=True, dtype=self.dtype,
                                                   attn_implementation='sdpa', output_loading_info=True)
        if info.get('missing_keys') or info.get('mismatched_keys') or info.get('unexpected_keys') or info.get('error_msgs'):
            raise ValueError('SAM 3 model files do not contain a complete compatible checkpoint')
        self.model = self.model.to('cuda').eval()
        # The pinned Transformers forward calculates boxes/logits before this
        # independent mask head. Dataset Studio consumes only box predictions.
        # Keep strict full-checkpoint validation above, then skip unused masks.
        class BoxOnlyDecoder(torch.nn.Module):
            def forward(self, **kwargs):
                return SimpleNamespace(pred_masks=None, semantic_seg=None, attentions=None)
        self.model.mask_decoder = BoxOnlyDecoder()
        self._prompt = None
        self._text_features = None
        self._text_mask = None
        self.identity.update(torch=torch.__version__, gpu=torch.cuda.get_device_name(0), dtype=str(self.dtype),
                             pipeline='boxes-cached-text/1')

    def prepare(self, image):
        """CPU-only preprocessing, also usable by the bounded prefetch worker."""
        return self.processor(images=image, return_tensors='pt')

    def predict_prepared(self, inputs, prompt, threshold):
        torch = self.torch
        original_sizes = inputs['original_sizes'].tolist()
        with torch.inference_mode(), torch.autocast('cuda', dtype=self.dtype):
            if prompt != self._prompt:
                text = self.processor(text=prompt, return_tensors='pt').to('cuda')
                features = self.model.get_text_features(**text, return_dict=True)
                self._text_features = features
                self._text_mask = text.get('attention_mask')
                self._prompt = prompt
            pixels = inputs['pixel_values'].to(device='cuda', dtype=self.dtype)
            output = self.model(pixel_values=pixels, text_embeds=self._text_features, attention_mask=self._text_mask)
        # Official object-detection postprocessor keeps boxes only, avoiding
        # full-resolution masks for every instance on an 8 GB GPU.
        results = self.processor.post_process_object_detection(output, threshold=threshold,
                                                               target_sizes=original_sizes)[0]
        boxes = results['boxes'].float().cpu().tolist()
        scores = results['scores'].float().cpu().tolist()
        height, width = original_sizes[0]
        accepted = []
        for box, score in zip(boxes, scores):
            x1, y1, x2, y2 = box
            clipped = [max(0., min(width, x1)), max(0., min(height, y1)),
                       max(0., min(width, x2)), max(0., min(height, y2))]
            if clipped[2]-clipped[0] >= 2 and clipped[3]-clipped[1] >= 2:
                accepted.append((clipped, score))
        return [x[0] for x in accepted], [x[1] for x in accepted]

    def predict(self, image, prompt, threshold):
        return self.predict_prepared(self.prepare(image), prompt, threshold)
